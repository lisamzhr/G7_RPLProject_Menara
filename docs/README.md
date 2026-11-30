# MENARA Documentation

Welcome to the central documentation for the **AI-Powered Roof Garden Monitoring System (MENARA)**.

## Documentation Index

| Category | Document | Description |
|---|---|---|
| **Architecture** | [System Architecture](architecture/system-architecture.md) | End-to-end component architecture, ingestion pipeline, AI agentic layer, and fail-safe controls. |
| **API** | [API Contract Specification](api/api-contract.md) | REST API endpoints, authentication (`JWT` & `X-Node-MAC`), request/response schemas, and error codes. |
| **API** | [E2E API Test Report](api/test-report.md) | Auto-generated live contract test report produced by `scripts/test_endpoints.py`. |
| **Hardware** | [ESP32 Firmware & Hardware Guide](hardware/firmware-guide.md) | Bill of materials, pin mapping, soil sensor calibration, mock firmware, LCD UI, and Captive Portal onboarding. |
| **Hardware** | [Hardware Circuit Diagram](hardware/circuit.md) | Schematic, power distribution, solar/battery charging stage, and GPIO wiring diagram. |
| **Domain** | [Horticultural Threshold Profiles](domain/thresholds.md) | Agronomic baseline microclimate profiles and literature citations by plant category. |
| **Operations** | [Deployment Guide](operations/deployment.md) | Production deployment instructions for Docker Compose, Supabase, Render, and Vercel/Cloudflare Pages. |
| **Testing** | [Software Test Plan](testing/test-plan.md) | ISO/IEC/IEEE 29119-aligned test strategy, suites, quality gates, and traceability matrix. |

## Related Module Guides

- [Project Overview & Quickstart](../README.md)
- [Project Domain Guidelines & Rules](../AGENTS.md)
- [AI Module Overview](../ai/README.md) and [Datasets Guide](../ai/data/datasets/README.md)
