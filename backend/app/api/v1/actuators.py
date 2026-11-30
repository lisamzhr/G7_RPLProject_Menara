"""Actuators router."""

from datetime import UTC, datetime, timedelta

from fastapi import APIRouter, Depends, HTTPException, status
from sqlalchemy import desc
from sqlalchemy.orm import Session

from app.core.database import get_db
from app.deps import get_current_user, get_zone_for_member, member_zone_ids
from app.models.actuator import Actuator
from app.models.base import ensure_utc
from app.models.control_action import ControlAction
from app.models.user import User
from app.schemas.alerts import (
    ActuatorCommandRequest,
    ActuatorCreate,
    ActuatorLastActionOut,
    ActuatorOut,
    ActuatorUpdate,
)
from app.services.command_service import DEFAULT_TYPE_CHANNELS

router = APIRouter()


def _serialize_actuator(db: Session, act: Actuator) -> ActuatorOut:
    """Serialize an Actuator row including its most recent ControlAction."""
    last_action = (
        db.query(ControlAction)
        .filter(ControlAction.actuator_id == act.id)
        .order_by(desc(ControlAction.requested_at))
        .first()
    )
    last_action_out = None
    if last_action:
        last_action_out = ActuatorLastActionOut(
            command=last_action.command,
            source=last_action.source,
            status=last_action.status,
            executed_at=ensure_utc(last_action.executed_at),
        )
    return ActuatorOut(
        id=act.id,
        zone_id=act.zone_id,
        name=act.name,
        type=act.type,
        driver=act.driver,
        channel=act.channel,
        gpio_pin=act.gpio_pin,
        max_on_seconds=act.max_on_seconds,
        min_interval_minutes=act.min_interval_minutes,
        status=act.status or "active",
        last_seen_at=ensure_utc(act.last_seen_at),
        last_action=last_action_out,
    )


def _get_member_actuator(db: Session, actuator_id: str, current_user: User) -> Actuator:
    """Return an actuator in the user's gardens or raise 404."""
    actuator = (
        db.query(Actuator)
        .filter(Actuator.id == actuator_id, Actuator.zone_id.in_(member_zone_ids(current_user)))
        .first()
    )
    if not actuator:
        raise HTTPException(status_code=status.HTTP_404_NOT_FOUND, detail="Actuator not found")
    return actuator


@router.get("", response_model=list[ActuatorOut], summary="List all actuators")
def list_actuators(
    zone_id: str | None = None,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    query = db.query(Actuator).filter(Actuator.zone_id.in_(member_zone_ids(current_user)))
    if zone_id:
        query = query.filter(Actuator.zone_id == zone_id)
    actuators = query.all()
    return [_serialize_actuator(db, act) for act in actuators]


@router.post(
    "",
    response_model=ActuatorOut,
    status_code=status.HTTP_201_CREATED,
    summary="Create a new actuator in a plant zone",
)
def create_actuator(
    req: ActuatorCreate,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    zone = get_zone_for_member(db, req.zone_id, current_user)
    channel = req.channel if req.channel is not None else DEFAULT_TYPE_CHANNELS.get(req.type)

    actuator = Actuator(
        zone_id=zone.id,
        name=req.name.strip() if req.name else None,
        type=req.type,
        driver=req.driver,
        channel=channel,
        gpio_pin=req.gpio_pin,
        max_on_seconds=req.max_on_seconds,
        min_interval_minutes=req.min_interval_minutes,
        status="active",
    )
    db.add(actuator)
    db.commit()
    db.refresh(actuator)
    return _serialize_actuator(db, actuator)


@router.get("/{id}", response_model=ActuatorOut, summary="Get details for a specific actuator")
def get_actuator(
    id: str,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    actuator = _get_member_actuator(db, id, current_user)
    return _serialize_actuator(db, actuator)


@router.patch("/{id}", response_model=ActuatorOut, summary="Update actuator configuration")
def update_actuator(
    id: str,
    req: ActuatorUpdate,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    actuator = _get_member_actuator(db, id, current_user)

    if req.name is not None:
        actuator.name = req.name.strip() or None
    if req.type is not None:
        actuator.type = req.type
    if req.driver is not None:
        actuator.driver = req.driver
    if req.channel is not None:
        actuator.channel = req.channel
    if req.gpio_pin is not None:
        actuator.gpio_pin = req.gpio_pin
    if req.max_on_seconds is not None:
        actuator.max_on_seconds = req.max_on_seconds
    if req.min_interval_minutes is not None:
        actuator.min_interval_minutes = req.min_interval_minutes
    if req.status is not None:
        actuator.status = req.status

    db.commit()
    db.refresh(actuator)
    return _serialize_actuator(db, actuator)


@router.delete("/{id}", status_code=status.HTTP_204_NO_CONTENT, summary="Delete an actuator")
def delete_actuator(
    id: str,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    actuator = _get_member_actuator(db, id, current_user)
    db.delete(actuator)
    db.commit()


@router.post("/{id}/command", summary="Queue manual actuator command")
def command_actuator(
    id: str,
    req: ActuatorCommandRequest,
    current_user: User = Depends(get_current_user),
    db: Session = Depends(get_db),
):
    actuator = _get_member_actuator(db, id, current_user)

    # Safety constraint: duration capped by max_on_seconds
    duration = min(req.duration_seconds, actuator.max_on_seconds)

    # Check cooldown interval if turning on
    if req.command == "turn_on":
        last_action = (
            db.query(ControlAction)
            .filter(ControlAction.actuator_id == id, ControlAction.command == "turn_on")
            .order_by(desc(ControlAction.requested_at))
            .first()
        )
        if last_action:
            min_cooldown = timedelta(minutes=actuator.min_interval_minutes)
            last_req = ensure_utc(last_action.requested_at)
            if last_req and (datetime.now(UTC) - last_req < min_cooldown):
                raise HTTPException(
                    status_code=status.HTTP_400_BAD_REQUEST,
                    detail=f"Actuator cooldown active. Minimum interval is {actuator.min_interval_minutes} minutes.",
                )

    cmd = ControlAction(
        actuator_id=id,
        command=req.command,
        duration_seconds=duration,
        source="user",
        status="pending",
    )
    db.add(cmd)
    db.commit()
    db.refresh(cmd)

    return {
        "status": "pending",
        "command_id": cmd.id,
        "message": f"Command '{req.command}' queued for node polling",
    }
