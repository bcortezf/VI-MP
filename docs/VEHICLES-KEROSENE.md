# Vehículos: notas desde Kerosene

Resumen de [`Kerosene/research/vehicles/NOTES.md`](https://github.com/ACDevkit/Kerosene/blob/main/research/vehicles/NOTES.md) relevante para ViMP.

| Tema | ViMP | Kerosene |
|------|------|----------|
| Variante / preset | `NODE_VEHSTATE` preset + `_APPLY_VEHICLE_PRESET_BY_HASH` | Igual + presets policia en `vehicles.txt` |
| Pintura RGB | `veh_paint=1`: ítems PAINT1/PAINT2 en VEHSTATE extendido | `vehcustom.cpp`, natives `0x5F92584040AFFA8B` / `0xF8D9720AB9633C40` |
| Sirena policial | `veh_siren=1`: flag `kSiren` + 4 part IDs (#70) | `siren.cpp`, `vmods::addPart` |
| Nitro | No sincronizado (solo local trainer) | Capacity natives en vehcustom |

Los clientes 0.2.x ignoran bytes extra en VEHSTATE; el flag `kPaintKnown` (128) indica 8 bytes de paint items siguientes.