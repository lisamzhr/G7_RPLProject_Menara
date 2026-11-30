from sqlalchemy import Column, DateTime, ForeignKey, Integer, String
from sqlalchemy.orm import relationship

from app.core.database import Base
from app.models.base import TimestampMixin, generate_uuid


class Actuator(Base, TimestampMixin):
    __tablename__ = "actuators"

    id = Column(String(36), primary_key=True, default=generate_uuid)
    zone_id = Column(String(36), ForeignKey("plant_zones.id", ondelete="CASCADE"), nullable=False)
    name = Column(String(100), nullable=True)
    type = Column(String(50), nullable=False)  # sprinkler, mister, grow_light, shade_net
    driver = Column(String(50), default="relay", nullable=False)  # relay, mock
    channel = Column(Integer, nullable=True)  # 1-based relay channel (1..4)
    gpio_pin = Column(Integer, nullable=True)
    max_on_seconds = Column(Integer, default=60, nullable=False)
    min_interval_minutes = Column(Integer, default=120, nullable=False)
    status = Column(String(20), default="active", nullable=False)  # active, offline, maintenance
    last_seen_at = Column(DateTime(timezone=True), nullable=True)

    zone = relationship("PlantZone", back_populates="actuators")
    control_actions = relationship(
        "ControlAction", back_populates="actuator", cascade="all, delete-orphan"
    )
