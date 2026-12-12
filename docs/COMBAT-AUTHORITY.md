# Combate PvP: modelo de autoridad

VI-MP no usa el netcode de GTA Online. El daño entre jugadores sigue el patrón **sensor en cliente, decisión en servidor** (como alt:V y muchos shooters dedicados), inspirado en ReVIved-MP.

## Flujo

1. El atacante detecta en su juego que su copia del otro perdió vida (o un disparo/cuerpo a cuerpo propio).
2. Envía **HIT** (blob) al servidor: objetivo, daño, arma.
3. El servidor valida en [`server/src/combat.rs`](../server/src/combat.rs) y [`server/src/pvp.rs`](../server/src/pvp.rs): no auto-golpe, distancia, rate limit, tope de daño, regla `vimp_pvp`, equipo pasivo.
4. Si los scripts están activos, dispara **weaponDamageEvent** (cancelable).
5. Si no se cancela, el servidor envía **HURT** al objetivo; el cliente aplica la vida autoritativa y replica el nodo HEALTH.

Los eventos **SHOOT** del protocolo v2 siguen siendo visuales (dirección del disparo); el daño real va por HIT/HURT.

## Convars

| Convar | Rol |
|--------|-----|
| `vimp_pvp` | `on`, `opt-in`, `teams`, `off` |
| `vimp_world_mode` | `empty` o `local` → `players_only` / `empty_world` en el cliente |

## Relación con FiveM

FiveM apoya en eventos de red del motor (`CEventNetwork...`). VI-MP emula solo lo que los recursos necesitan (`weaponDamageEvent`, HEALTH en state bags/nodos) sin confiar en el cliente para el daño final.