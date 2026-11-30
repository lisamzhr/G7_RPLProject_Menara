"""Scheduled job: check node health and flag offline sensors."""

import logging
from datetime import UTC, datetime, timedelta

from app.core.config import settings
from app.core.database import SessionLocal
from app.models.actuator import Actuator
from app.models.base import ensure_utc
from app.models.sensor_node import SensorNode
from app.services.notification_service import create_system_alert

logger = logging.getLogger("roofgarden.jobs.check_node_health")


def job_check_node_health():
    logger.info("Executing scheduled job: check_node_health")
    db = SessionLocal()
    try:
        nodes = db.query(SensorNode).all()
        now = datetime.now(UTC)
        # 3x send interval (default: 3 * 300s = 900s = 15m)
        offline_threshold_sec = (
            settings.NODE_OFFLINE_THRESHOLD_FACTOR * settings.DEFAULT_NODE_SEND_INTERVAL_S
        )
        cutoff = now - timedelta(seconds=offline_threshold_sec)

        for node in nodes:
            last_seen = ensure_utc(node.last_seen_at)
            if (not last_seen or last_seen < cutoff) and node.status != "offline":
                node.status = "offline"
                create_system_alert(
                    db=db,
                    zone_id=node.zone_id,
                    level="warning",
                    alert_type="node_offline",
                    message=f"Sensor node '{node.id}' is offline: no telemetry received for over {int(offline_threshold_sec / 60)} minutes.",
                    requires_confirmation=False,
                )

        # Check relay actuator health against heartbeat/polling cutoff
        actuators = db.query(Actuator).filter(Actuator.driver == "relay").all()
        for act in actuators:
            if act.status in ("offline", "maintenance"):
                continue

            act_last_seen = ensure_utc(act.last_seen_at)
            is_stale = False
            if act_last_seen is not None:
                is_stale = act_last_seen < cutoff
            else:
                zone_nodes = [n for n in nodes if n.zone_id == act.zone_id]
                has_recent_node = any(
                    ensure_utc(n.last_seen_at) is not None and ensure_utc(n.last_seen_at) >= cutoff
                    for n in zone_nodes
                )
                has_offline_node = any(n.status == "offline" for n in zone_nodes)
                is_stale = has_offline_node and not has_recent_node

            if is_stale:
                act.status = "offline"
                label = act.name or f"{act.type} (ch {act.channel or 1})"
                create_system_alert(
                    db=db,
                    zone_id=act.zone_id,
                    level="warning",
                    alert_type="actuator_offline",
                    message=f"Actuator '{label}' is offline: no node heartbeat received for over {int(offline_threshold_sec / 60)} minutes.",
                    requires_confirmation=False,
                )
        db.commit()
    except Exception as e:
        logger.error(f"Error checking node health: {e}")
    finally:
        db.close()
