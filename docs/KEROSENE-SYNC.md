# Kerosene → ViMP: matriz de sync

Referencia para portar técnicas de [Kerosene](https://github.com/ACDevkit/Kerosene) (MIT) a [ViMP-develop](../README.md) (GPL). Clone local: `c:\Projects\Kerosene`.

| Área ViMP | Archivos ViMP | Equivalente Kerosene | Hueco / acción |
|-----------|---------------|----------------------|----------------|
| Ropa (red) | `client/outfit.h`, `outfitsync.h` | `src/metaped.cpp`, `wardrobe.cpp`, `wearlook.cpp`, `looks.cpp` | Pool outfit vs MetaPed live dress; 1:1 por clave → `outfit_mode`, format 2 |
| Vehículo | `client/vehsync.h`, `vehstate.h` | `src/vehcustom.cpp`, `vehmods.cpp` | RGB y sirena si preset no alcanza → campos opcionales VEHSTATE |
| Animación | `client/animsync.h`, `anim.h` | `src/animations.cpp`, `animations_data.inc` | Emotes → `EVENT_SCENARIO` (diseño) |
| Armas | `client/weaponsync.h` | `src/weapons.cpp` | Give real documentado en Kerosene; wire sin cambio |
| Audit | `client/syncreport.h`, mirror | `src/selftest.cpp`, `tests/sim/` | Checklist dev en `outfitdiag.h` |
| Datos | `client/speclists.h`, `tools/` | `data/vehicles.txt`, `data/peds.txt` | `tools/sync-catalog.cmd` |

Research útil en Kerosene: `research/wardrobe/NOTES.md`, `research/vehicles/NOTES.md`.

No portar: menú trainer, mundo/clima, body shape (nodo nuevo futuro).