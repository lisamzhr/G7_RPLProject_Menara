"""Add actuator channel, gpio_pin, name, status, and last_seen_at columns.

Revision ID: 005_add_actuator_channel_and_health
Revises: 004_drop_knowledge_chunks
Create Date: 2026-11-30 23:00:00.000000

"""

import sqlalchemy as sa

from alembic import op

# revision identifiers, used by Alembic.
revision = "005_add_actuator_channel_and_health"
down_revision = "004_drop_knowledge_chunks"
branch_labels = None
depends_on = None


def upgrade() -> None:
    bind = op.get_bind()
    inspector = sa.inspect(bind)
    if not inspector.has_table("actuators"):
        return

    existing_cols = {col["name"] for col in inspector.get_columns("actuators")}
    if "name" not in existing_cols:
        op.add_column("actuators", sa.Column("name", sa.String(length=100), nullable=True))
    if "channel" not in existing_cols:
        op.add_column("actuators", sa.Column("channel", sa.Integer(), nullable=True))
    if "gpio_pin" not in existing_cols:
        op.add_column("actuators", sa.Column("gpio_pin", sa.Integer(), nullable=True))
    if "status" not in existing_cols:
        op.add_column(
            "actuators",
            sa.Column(
                "status",
                sa.String(length=20),
                server_default="active",
                nullable=False,
            ),
        )
    if "last_seen_at" not in existing_cols:
        op.add_column(
            "actuators",
            sa.Column("last_seen_at", sa.DateTime(timezone=True), nullable=True),
        )


def downgrade() -> None:
    bind = op.get_bind()
    inspector = sa.inspect(bind)
    if not inspector.has_table("actuators"):
        return

    existing_cols = {col["name"] for col in inspector.get_columns("actuators")}
    for col_name in ("last_seen_at", "status", "gpio_pin", "channel", "name"):
        if col_name in existing_cols:
            op.drop_column("actuators", col_name)
