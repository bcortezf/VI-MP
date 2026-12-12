# Emotes / scenarios (diseño)

Inspirado en [Kerosene](https://github.com/ACDevkit/Kerosene) `animations_data.inc` (1424 escenarios). **No implementado en el cliente aún.**

## Protocolo

- Constante reservada: `EVENT_SCENARIO` (6) en [`proto/src/lib.rs`](../proto/src/lib.rs).
- Payload propuesto: `u32 scenario_hash` (joaat del nombre), `u16 duration_ms` (0 = hasta cancelar), opcional `u8 flags`.

## Cliente

- Solo en ped copia con **ped guard** activo ([`animsync.h`](../client/animsync.h)).
- Reproducir con el mismo task que Kerosene usa en `animations.cpp` (validar en mirror antes de activar por defecto).
- Lista blanca inicial: subset de escenarios de pie sin props (extraer de `c:\Projects\Kerosene\src\animations_data.inc`).

## Configuración futura

```ini
emote_sync=0
```

## Referencia

- [`docs/KEROSENE-SYNC.md`](KEROSENE-SYNC.md)