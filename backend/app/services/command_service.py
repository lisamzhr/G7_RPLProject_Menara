"""Actuator command dispatch and management service."""

from datetime import UTC, datetime

from sqlalchemy.orm import Session

from app.models.actuator import Actuator
from app.models.base import ensure_utc
from app.models.control_action import ControlAction
from app.models.sensor_node import SensorNode

DEFAULT_TYPE_CHANNELS: dict[str, int] = {
    "sprinkler": 1,
    "valve": 1,
    "pump": 1,
    "mister": 2,
    "grow_light": 3,
    "shade_net": 4,
}


def resolve_actuator_channel(actuator: Actuator) -> int:
    """Resolve the 1-based relay channel for an actuator."""
    if actuator.channel is not None:
        return actuator.channel
    return DEFAULT_TYPE_CHANNELS.get(actuator.type, 1)


def record_node_heartbeat(
    db: Session,
    node: SensorNode,
    reported_channels: list[int] | None = None,
) -> int:
    """Refresh last_seen_at and status on a node and its zone actuators."""
    now = datetime.now(UTC)
    node.last_seen_at = now
    if node.status != "maintenance":
        node.status = "active"

    actuators = db.query(Actuator).filter(Actuator.zone_id == node.zone_id).all()
    if not actuators:
        return 0

    if reported_channels:
        channel_set = set(reported_channels)
        matched = [a for a in actuators if resolve_actuator_channel(a) in channel_set]
        targets = matched if matched else [a for a in actuators if a.channel is None]
    else:
        targets = actuators

    updated = 0
    for act in targets:
        act.last_seen_at = now
        if act.status != "maintenance":
            act.status = "active"
        updated += 1
    return updated


def get_pending_commands_for_node(db: Session, node_id: str) -> list[ControlAction]:
    """Retrieve pending actuator commands associated with the node's plant zone in FIFO order."""
    node = db.query(SensorNode).filter(SensorNode.id == node_id).first()
    if not node:
        return []

    actuator_ids = [a.id for a in node.zone.actuators]
    if not actuator_ids:
        return []

    return (
        db.query(ControlAction)
        .filter(ControlAction.actuator_id.in_(actuator_ids), ControlAction.status == "pending")
        .order_by(ControlAction.requested_at.asc())
        .all()
    )


def acknowledge_command(
    db: Session,
    command_id: str,
    status: str,
    result: str | None = None,
    executed_at: datetime | None = None,
    node_id: str | None = None,
) -> bool:
    """Update command execution result from node confirmation."""
    action = db.query(ControlAction).filter(ControlAction.id == command_id).first()
    if not action:
        return False

    # Verify that the command actuator belongs to the node's zone
    if node_id:
        node = db.query(SensorNode).filter(SensorNode.id == node_id).first()
        if not node or not action.actuator or action.actuator.zone_id != node.zone_id:
            return False

    action.status = status
    if executed_at:
        action.executed_at = ensure_utc(executed_at)
    else:
        action.executed_at = datetime.now(UTC)

    if result:
        action.result = result

    db.commit()
    return True
