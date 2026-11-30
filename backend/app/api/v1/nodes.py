"""Sensor node polling, command confirmation, and dynamic MAC registration router."""

import uuid
from datetime import UTC, datetime

from fastapi import APIRouter, Depends, Header, HTTPException, status
from sqlalchemy.orm import Session

from app.core.database import get_db
from app.deps import get_current_user, get_zone_for_member, member_zone_ids
from app.models.base import ensure_utc
from app.models.sensor_node import SensorNode
from app.models.user import User
from app.schemas.nodes import (
    CommandAckRequest,
    CommandAckResponse,
    NodeCommandOut,
    NodeHeartbeatRequest,
    NodeHeartbeatResponse,
    SensorNodeOut,
    SensorNodeRegister,
    SensorNodeUpdate,
    normalize_mac,
)
from app.services.command_service import (
    acknowledge_command,
    get_pending_commands_for_node,
    record_node_heartbeat,
    resolve_actuator_channel,
)

router = APIRouter()


def _mac_lookup_value(id_or_mac: str) -> str:
    """Normalize id_or_mac if it is a valid MAC address, else return uppercased value."""
    try:
        return normalize_mac(id_or_mac)
    except ValueError:
        return id_or_mac.upper()


def _get_member_node(db: Session, id_or_mac: str, current_user: User) -> SensorNode:
    """Return a sensor node in the user's gardens matching id or MAC address, or raise 404."""
    mac_val = _mac_lookup_value(id_or_mac)
    node = (
        db.query(SensorNode)
        .filter(
            (SensorNode.id == id_or_mac) | (SensorNode.mac_address == mac_val),
            SensorNode.zone_id.in_(member_zone_ids(current_user)),
        )
        .first()
    )
    if not node:
        raise HTTPException(status_code=status.HTTP_404_NOT_FOUND, detail="Sensor node not found")
    return node


def _authenticate_node_by_mac(
    db: Session, id_or_mac: str, x_node_mac: str | None
) -> SensorNode:
    """Resolve a sensor node by id or MAC and authenticate via X-Node-MAC header."""
    mac_val = _mac_lookup_value(id_or_mac)
    node = (
        db.query(SensorNode)
        .filter((SensorNode.id == id_or_mac) | (SensorNode.mac_address == mac_val))
        .first()
    )
    if not node:
        raise HTTPException(status_code=status.HTTP_404_NOT_FOUND, detail="Node not found")

    if not x_node_mac:
        raise HTTPException(
            status_code=status.HTTP_401_UNAUTHORIZED,
            detail="Missing required X-Node-MAC header",
        )

    try:
        clean_mac = normalize_mac(x_node_mac)
    except ValueError:
        raise HTTPException(
            status_code=status.HTTP_400_BAD_REQUEST, detail="Invalid MAC header format"
        )

    if clean_mac != node.mac_address:
        raise HTTPException(
            status_code=status.HTTP_401_UNAUTHORIZED, detail="Invalid MAC credentials"
        )

    node.last_seen_at = datetime.now(UTC)
    node.status = "active"
    return node


@router.get("", response_model=list[SensorNodeOut], summary="List all sensor nodes in user's gardens")
def list_nodes(
    zone_id: str | None = None,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    query = db.query(SensorNode).filter(SensorNode.zone_id.in_(member_zone_ids(current_user)))
    if zone_id:
        query = query.filter(SensorNode.zone_id == zone_id)
    nodes = query.all()
    return [
        SensorNodeOut(
            id=n.id,
            mac_address=n.mac_address,
            name=n.name,
            zone_id=n.zone_id,
            zone_label=n.zone.label if n.zone else None,
            last_seen_at=ensure_utc(n.last_seen_at),
            status=n.status,
            created_at=ensure_utc(n.created_at),
        )
        for n in nodes
    ]


@router.post("", response_model=SensorNodeOut, status_code=status.HTTP_201_CREATED, summary="Register an ESP32 sensor node by MAC address")
def register_node(
    node_in: SensorNodeRegister,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    if not node_in.zone_id:
        raise HTTPException(
            status_code=status.HTTP_422_UNPROCESSABLE_ENTITY,
            detail="zone_id is required to register a sensor node",
        )
    zone = get_zone_for_member(db, node_in.zone_id, current_user)

    existing = db.query(SensorNode).filter(SensorNode.mac_address == node_in.mac_address).first()
    if existing:
        raise HTTPException(
            status_code=status.HTTP_409_CONFLICT,
            detail=f"A sensor node with MAC address '{node_in.mac_address}' is already registered",
        )

    node_id = f"esp32-{node_in.mac_address.replace(':', '').lower()}"
    if db.query(SensorNode).filter(SensorNode.id == node_id).first():
        node_id = f"{node_id}-{uuid.uuid4().hex[:6]}"

    new_node = SensorNode(
        id=node_id,
        mac_address=node_in.mac_address,
        name=node_in.name or f"Sensor Node ({node_in.mac_address[-8:]})",
        zone_id=zone.id,
        status="active",
    )
    db.add(new_node)
    db.commit()
    db.refresh(new_node)
    return SensorNodeOut(
        id=new_node.id,
        mac_address=new_node.mac_address,
        name=new_node.name,
        zone_id=new_node.zone_id,
        zone_label=zone.label,
        last_seen_at=ensure_utc(new_node.last_seen_at),
        status=new_node.status,
        created_at=ensure_utc(new_node.created_at),
    )


@router.get("/{id}", response_model=SensorNodeOut, summary="Get details for a specific sensor node")
def get_node(
    id: str,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    node = _get_member_node(db, id, current_user)
    return SensorNodeOut(
        id=node.id,
        mac_address=node.mac_address,
        name=node.name,
        zone_id=node.zone_id,
        zone_label=node.zone.label if node.zone else None,
        last_seen_at=ensure_utc(node.last_seen_at),
        status=node.status,
        created_at=ensure_utc(node.created_at),
    )


@router.patch("/{id}", response_model=SensorNodeOut, summary="Update sensor node name or plant zone")
def update_node(
    id: str,
    node_update: SensorNodeUpdate,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    node = _get_member_node(db, id, current_user)

    if node_update.name is not None:
        node.name = node_update.name.strip() or None
    if node_update.zone_id is not None:
        new_zone = get_zone_for_member(db, node_update.zone_id, current_user)
        node.zone_id = new_zone.id

    db.commit()
    db.refresh(node)
    return SensorNodeOut(
        id=node.id,
        mac_address=node.mac_address,
        name=node.name,
        zone_id=node.zone_id,
        zone_label=node.zone.label if node.zone else None,
        last_seen_at=ensure_utc(node.last_seen_at),
        status=node.status,
        created_at=ensure_utc(node.created_at),
    )


@router.delete("/{id}", status_code=status.HTTP_204_NO_CONTENT, summary="Delete / unregister a sensor node")
def delete_node(
    id: str,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    node = _get_member_node(db, id, current_user)

    db.delete(node)
    db.commit()


@router.get(
    "/{id}/commands",
    response_model=list[NodeCommandOut],
    summary="Poll pending actuator commands for sensor node (authenticated via X-Node-MAC)",
)
def get_node_commands(
    id: str,
    x_node_mac: str | None = Header(None, alias="X-Node-MAC"),
    db: Session = Depends(get_db),
):
    node = _authenticate_node_by_mac(db, id, x_node_mac)
    record_node_heartbeat(db, node)
    db.commit()

    pending = get_pending_commands_for_node(db, node.id)
    return [
        NodeCommandOut(
            command_id=cmd.id,
            actuator_id=cmd.actuator_id,
            actuator_type=cmd.actuator.type if cmd.actuator else None,
            channel=resolve_actuator_channel(cmd.actuator) if cmd.actuator else None,
            command=cmd.command,
            duration_seconds=cmd.duration_seconds,
            requested_at=cmd.requested_at,
        )
        for cmd in pending
    ]


@router.post(
    "/{id}/heartbeat",
    response_model=NodeHeartbeatResponse,
    summary="Report node and actuator channel health heartbeat (authenticated via X-Node-MAC)",
)
def post_node_heartbeat(
    id: str,
    heartbeat: NodeHeartbeatRequest,
    x_node_mac: str | None = Header(None, alias="X-Node-MAC"),
    db: Session = Depends(get_db),
):
    node = _authenticate_node_by_mac(db, id, x_node_mac)
    reported_channels = [item.channel for item in heartbeat.actuators] if heartbeat.actuators else None
    actuators_updated = record_node_heartbeat(db, node, reported_channels=reported_channels)
    db.commit()
    return NodeHeartbeatResponse(
        status="ok",
        node_id=node.id,
        server_time=datetime.now(UTC),
        actuators_updated=actuators_updated,
    )


@router.post(
    "/{id}/commands/{cid}/ack",
    response_model=CommandAckResponse,
    summary="Confirm execution of an actuator command (authenticated via X-Node-MAC)",
)
def ack_node_command(
    id: str,
    cid: str,
    ack: CommandAckRequest,
    x_node_mac: str | None = Header(None, alias="X-Node-MAC"),
    db: Session = Depends(get_db),
):
    node = _authenticate_node_by_mac(db, id, x_node_mac)

    success = acknowledge_command(
        db=db,
        command_id=cid,
        status=ack.status,
        result=ack.result,
        executed_at=ack.executed_at,
        node_id=node.id,
    )
    if not success:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail="Command not found or does not belong to this node",
        )

    db.commit()
    return CommandAckResponse(status="acknowledged", command_id=cid)
