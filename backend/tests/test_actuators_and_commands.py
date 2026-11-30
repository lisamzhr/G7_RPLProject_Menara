"""Tests for actuator listing, state formatting, command safety caps, cooldowns, and scoping."""

from datetime import UTC, datetime, timedelta

from app.core.security import create_access_token
from app.models.actuator import Actuator
from app.models.control_action import ControlAction
from app.models.plant_zone import PlantZone
from app.models.user import User


def test_list_actuators_with_last_action(client, db_session):
    zone = db_session.query(PlantZone).first()
    act = Actuator(
        zone_id=zone.id,
        type="sprinkler",
        driver="relay",
        max_on_seconds=60,
        min_interval_minutes=120,
    )
    db_session.add(act)
    db_session.commit()

    # Add historical control action
    action = ControlAction(
        actuator_id=act.id,
        command="turn_on",
        duration_seconds=30,
        source="user",
        status="acked",
        executed_at=datetime.now(UTC) - timedelta(minutes=10),
    )
    db_session.add(action)
    db_session.commit()

    res = client.get("/api/v1/actuators")
    assert res.status_code == 200
    data = res.json()
    assert len(data) >= 1
    target = next((a for a in data if a["id"] == act.id), None)
    assert target is not None
    assert target["type"] == "sprinkler"
    assert target["last_action"] is not None
    assert target["last_action"]["command"] == "turn_on"
    assert target["last_action"]["status"] == "acked"


def test_list_actuators_filter_by_zone(client, db_session):
    zone = db_session.query(PlantZone).first()
    res = client.get(f"/api/v1/actuators?zone_id={zone.id}")
    assert res.status_code == 200
    for a in res.json():
        assert a["zone_id"] == zone.id


def test_list_actuators_outsider_isolation(client, db_session):
    outsider = User(name="Outsider", email="outsider@garden.id", role="gardener")
    db_session.add(outsider)
    db_session.commit()

    token = create_access_token({"sub": outsider.id, "email": outsider.email, "role": outsider.role})
    res = client.get("/api/v1/actuators", headers={"Authorization": f"Bearer {token}"})
    assert res.status_code == 200
    assert res.json() == []


def test_command_actuator_caps_duration(client, db_session):
    zone = db_session.query(PlantZone).first()
    act = Actuator(
        zone_id=zone.id,
        type="valve",
        driver="relay",
        max_on_seconds=45,
        min_interval_minutes=30,
    )
    db_session.add(act)
    db_session.commit()

    # Request 120s -> should be capped to 45s
    res = client.post(
        f"/api/v1/actuators/{act.id}/command",
        json={"command": "turn_on", "duration_seconds": 120},
    )
    assert res.status_code == 200
    assert res.json()["status"] == "pending"

    action = db_session.query(ControlAction).filter(ControlAction.actuator_id == act.id).first()
    assert action is not None
    assert action.duration_seconds == 45


def test_command_actuator_cooldown_rejection(client, db_session):
    zone = db_session.query(PlantZone).first()
    act = Actuator(
        zone_id=zone.id,
        type="pump",
        driver="relay",
        max_on_seconds=60,
        min_interval_minutes=60,
    )
    db_session.add(act)
    db_session.commit()

    # First turn_on works
    res1 = client.post(
        f"/api/v1/actuators/{act.id}/command",
        json={"command": "turn_on", "duration_seconds": 30},
    )
    assert res1.status_code == 200

    # Second turn_on within cooldown -> 400
    res2 = client.post(
        f"/api/v1/actuators/{act.id}/command",
        json={"command": "turn_on", "duration_seconds": 30},
    )
    assert res2.status_code == 400
    assert "cooldown" in res2.json()["detail"].lower()

    # But turn_off is always allowed during cooldown
    res_off = client.post(
        f"/api/v1/actuators/{act.id}/command",
        json={"command": "turn_off"},
    )
    assert res_off.status_code == 200


def test_actuator_crud_lifecycle_and_validation(client, db_session):
    zone = db_session.query(PlantZone).first()

    # Create grow_light without explicit channel -> auto-assigned channel 3
    create_res = client.post(
        "/api/v1/actuators",
        json={
            "zone_id": zone.id,
            "type": "grow_light",
            "name": "Top Grow Light",
            "gpio_pin": 33,
            "max_on_seconds": 120,
            "min_interval_minutes": 15,
        },
    )
    assert create_res.status_code == 201
    created = create_res.json()
    assert created["channel"] == 3
    assert created["gpio_pin"] == 33
    assert created["status"] == "active"
    act_id = created["id"]

    # Invalid channel > 4 rejected
    bad_res = client.post(
        "/api/v1/actuators",
        json={"zone_id": zone.id, "type": "sprinkler", "channel": 5},
    )
    assert bad_res.status_code == 422

    # Get single actuator
    get_res = client.get(f"/api/v1/actuators/{act_id}")
    assert get_res.status_code == 200
    assert get_res.json()["name"] == "Top Grow Light"

    # Update actuator
    patch_res = client.patch(
        f"/api/v1/actuators/{act_id}",
        json={"name": "Updated Light", "channel": 4, "status": "maintenance"},
    )
    assert patch_res.status_code == 200
    assert patch_res.json()["name"] == "Updated Light"
    assert patch_res.json()["channel"] == 4
    assert patch_res.json()["status"] == "maintenance"

    # Outsider cannot get, patch, or delete
    outsider = User(name="Outsider2", email="outsider2@garden.id", role="gardener")
    db_session.add(outsider)
    db_session.commit()
    outsider_token = create_access_token(
        {"sub": outsider.id, "email": outsider.email, "role": outsider.role}
    )
    outsider_headers = {"Authorization": f"Bearer {outsider_token}"}
    assert client.get(f"/api/v1/actuators/{act_id}", headers=outsider_headers).status_code == 404
    assert client.delete(f"/api/v1/actuators/{act_id}", headers=outsider_headers).status_code == 404

    # Delete actuator
    del_res = client.delete(f"/api/v1/actuators/{act_id}")
    assert del_res.status_code == 204
    assert client.get(f"/api/v1/actuators/{act_id}").status_code == 404

