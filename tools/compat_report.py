"""Writes docs/FIVEM-NATIVES.md: which of FiveM's functions VI:MP has today, counted from the sources.

It reads names only (API facts), never code:
  - FiveM's own natives: ext/native-decls/*.md of a citizenfx/fivem checkout (name, side, game).
  - GTA V's natives as FiveM names them: ext/natives/natives_stash/gta_universal.lua.
  - VI:MP: server/src/prelude.lua (+ prelude_compat.lua) and client/natives_fivem.inc.
  - GTA VI's natives: ViceHook's data/natives-*.json.

    python tools/compat_report.py [fivem checkout] [ViceHook folder]
"""
import collections
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
FIVEM = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else str(ROOT.parent / "cfx-ref" / "fivem"))
VH = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else str(ROOT.parent / "vicehook"))

# The game natives that FiveM resources call the most (hand-picked from ESX, QBCore, ox and
# pma-voice client code), to see at a glance what a typical resource would find.
COMMON = """
PlayerPedId PlayerId GetEntityCoords SetEntityCoords SetEntityCoordsNoOffset GetEntityHeading SetEntityHeading
GetEntityRotation SetEntityRotation GetEntityVelocity SetEntityVelocity GetEntityModel DoesEntityExist DeleteEntity
FreezeEntityPosition SetEntityVisible SetEntityInvincible SetEntityCollision SetEntityAlpha GetEntityHealth
SetEntityHealth GetEntityMaxHealth IsEntityDead SetEntityAsMissionEntity SetEntityAsNoLongerNeeded
AttachEntityToEntity DetachEntity GetOffsetFromEntityInWorldCoords GetEntityForwardVector IsEntityAVehicle IsEntityAPed
GetHashKey RequestModel HasModelLoaded SetModelAsNoLongerNeeded IsModelInCdimage IsModelValid
CreatePed CreateVehicle CreateObject CreateObjectNoOffset DeletePed DeleteVehicle DeleteObject
SetPlayerModel GetPlayerPed GetPlayerName GetPlayerServerId NetworkIsPlayerActive IsPedAPlayer
IsPedInAnyVehicle GetVehiclePedIsIn GetVehiclePedIsUsing GetPedInVehicleSeat TaskWarpPedIntoVehicle SetPedIntoVehicle
TaskLeaveVehicle TaskEnterVehicle IsPedOnFoot IsPedDeadOrDying IsPedFatallyInjured IsPedRagdoll SetPedToRagdoll
ClearPedTasks ClearPedTasksImmediately TaskPlayAnim StopAnimTask IsEntityPlayingAnim RequestAnimDict HasAnimDictLoaded
RemoveAnimDict TaskStartScenarioInPlace TaskGoToCoordAnyMeans TaskGoStraightToCoord TaskStandStill TaskTurnPedToFaceEntity
SetPedComponentVariation GetPedDrawableVariation SetPedPropIndex ClearPedProp SetPedDefaultComponentVariation
SetPedArmour GetPedArmour SetPedCanRagdoll SetPedMaxHealth ResurrectPed ReviveInjuredPed NetworkResurrectLocalPlayer
GiveWeaponToPed RemoveWeaponFromPed RemoveAllPedWeapons GetSelectedPedWeapon SetCurrentPedWeapon HasPedGotWeapon
SetPedAmmo GetAmmoInPedWeapon IsPedArmed IsPedShooting IsPlayerFreeAiming GetCurrentPedWeapon
SetVehicleNumberPlateText GetVehicleNumberPlateText SetVehicleEngineOn GetIsVehicleEngineRunning SetVehicleDoorsLocked
GetVehicleDoorLockStatus SetVehicleFuelLevel GetVehicleFuelLevel SetVehicleFixed SetVehicleDeformationFixed
SetVehicleEngineHealth GetVehicleEngineHealth GetVehicleBodyHealth SetVehicleBodyHealth SetVehicleColours
SetVehicleCustomPrimaryColour SetVehicleMod GetVehicleMod SetVehicleModKit SetVehicleDirtLevel SetVehicleOnGroundProperly
SetVehicleUndriveable SetVehicleForwardSpeed GetVehicleClass GetDisplayNameFromVehicleModel SetVehicleDoorOpen
SetVehicleDoorShut SetVehicleLights SetVehicleSiren IsVehicleSeatFree GetVehicleMaxNumberOfPassengers GetClosestVehicle
IsControlPressed IsControlJustPressed IsControlJustReleased IsDisabledControlPressed IsDisabledControlJustPressed
DisableControlAction EnableControlAction DisableAllControlActions GetControlNormal GetDisabledControlNormal
DrawMarker DrawRect DrawSprite DrawLine DrawText SetTextFont SetTextScale SetTextColour SetTextEntry AddTextComponentString
BeginTextCommandDisplayText EndTextCommandDisplayText AddTextComponentSubstringPlayerName BeginTextCommandDisplayHelp
EndTextCommandDisplayHelp BeginTextCommandThefeedPost EndTextCommandThefeedPostTicker SetDrawOrigin ClearDrawOrigin
World3dToScreen2d GetScreenCoordFromWorldCoord RequestStreamedTextureDict HasStreamedTextureDictLoaded
AddBlipForCoord AddBlipForEntity AddBlipForRadius RemoveBlip SetBlipSprite SetBlipColour SetBlipScale SetBlipAsShortRange
SetBlipRoute BeginTextCommandSetBlipName EndTextCommandSetBlipName DoesBlipExist SetNewWaypoint
GetGameplayCamCoord GetGameplayCamRot GetGameplayCamFov CreateCam SetCamCoord SetCamRot SetCamActive RenderScriptCams
DestroyCam SetCamFov PointCamAtEntity GetGameplayCamRelativeHeading SetGameplayCamRelativeHeading
DoScreenFadeIn DoScreenFadeOut IsScreenFadedOut IsScreenFadedIn ShutdownLoadingScreen DisplayRadar DisplayHud
HideHudComponentThisFrame SetPauseMenuActive IsPauseMenuActive
GetGameTimer GetFrameTime GetDistanceBetweenCoords GetGroundZFor_3dCoord GetStreetNameAtCoord GetNameOfZone
GetClockHours GetClockMinutes NetworkOverrideClockTime SetClockTime SetWeatherTypeNowPersist SetWeatherTypeNow
SetOverrideWeather ClearOverrideWeather PauseClock
StartShapeTestRay GetShapeTestResult StartExpensiveSynchronousShapeTestLosProbe StartShapeTestLosProbe
PlaySoundFrontend PlaySound StopSound RequestScriptAudioBank
AddExplosion ShootSingleBulletBetweenCoords StartScriptFire StopFireInRange
RequestCollisionAtCoord HasCollisionLoadedAroundEntity SetFocusPosAndVel ClearFocus NewLoadSceneStart
RequestNamedPtfxAsset HasNamedPtfxAssetLoaded UseParticleFxAsset StartParticleFxLoopedOnEntity StopParticleFxLooped
NetworkGetNetworkIdFromEntity NetworkGetEntityFromNetworkId NetworkDoesNetworkIdExist NetworkRequestControlOfEntity
NetworkHasControlOfEntity NetworkGetEntityOwner NetworkIsSessionStarted NetworkSetFriendlyFireOption
SetCanAttackFriendly SetPlayerInvincible SetPlayerControl SetPlayerWantedLevel ClearPlayerWantedLevel
SetMaxWantedLevel GetPlayerWantedLevel SetPoliceIgnorePlayer SetEveryoneIgnorePlayer
SetPedDensityMultiplierThisFrame SetVehicleDensityMultiplierThisFrame SetRandomVehicleDensityMultiplierThisFrame
SetParkedVehicleDensityMultiplierThisFrame SetScenarioPedDensityMultiplierThisFrame ClearAreaOfVehicles ClearAreaOfPeds
SetRelationshipBetweenGroups AddRelationshipGroup SetPedRelationshipGroupHash GetPedBoneIndex GetPedBoneCoords
GetWorldPositionOfEntityBone GetEntityBoneIndexByName DecorSetInt DecorGetInt DecorExistOn DecorRegister
""".split()


def pascal(name):
    return "".join(p[:1].upper() + p[1:].lower() for p in name.split("_") if p)


def cfx_natives():
    """{ FiveM name: (side, game) } from the native-decls markdown headers."""
    out = {}
    for f in sorted((FIVEM / "ext" / "native-decls").glob("*.md")):
        text = f.read_text(encoding="utf-8", errors="replace")
        m = re.match(r"---\n(.*?)\n---", text, re.S)
        fm = dict(re.findall(r"(\w+):\s*(\S+)", m.group(1))) if m else {}
        out[f.stem] = (fm.get("apiset", "client"), fm.get("game", "any"))
    return out


def gta5_natives():
    """{ FiveM name: namespace } of GTA V's named natives."""
    text = (FIVEM / "ext" / "natives" / "natives_stash" / "gta_universal.lua").read_text(encoding="utf-8", errors="replace")
    out = {}
    for m in re.finditer(r'native "([^"]+)"(.*?)(?=\nnative "|\Z)', text, re.S):
        name = m.group(1).lstrip("_")
        if re.match(r"(N_)?0x", name, re.I):
            continue
        ns = re.search(r'ns "([^"]+)"', m.group(2))
        out[pascal(name)] = ns.group(1) if ns else "?"
    return out


def vimp_lua(path):
    """The globals a prelude defines, by side: 'shared', 'server' or 'client'."""
    side, out = "shared", {}
    if not path.is_file():
        return out
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.startswith("if IS_SERVER then"):
            side = "server"
        elif line.startswith("if not IS_SERVER then"):
            side = "client"
        elif line.startswith("else") and side in ("server", "client"):
            side = "client" if side == "server" else "server"
        elif line.startswith("end"):
            side = "shared"
        for pat in (r"^\s*function ([A-Z]\w*)\(", r"^\s*([A-Z]\w*) = "):
            m = re.match(pat, line)
            if m and not line.lstrip().startswith("local"):
                out.setdefault(m.group(1), side)
    return out


def vi_natives():
    """GTA VI's natives from ViceHook: ({ FiveM name } with a checked name, { FiveM name } with a guide name)."""
    src = sorted((VH / "data").glob("natives-*.json"))[-1]
    db = json.loads(src.read_text(encoding="utf-8"))["natives"]
    plain, guide = set(), set()
    for name in db:
        if re.match(r"_?(N_)?0x", name, re.I):
            continue
        (guide if name.startswith("_") else plain).add(pascal(name))
    return plain, guide, len(db)


def main():
    cfx = cfx_natives()
    v5 = gta5_natives()
    lua = vimp_lua(ROOT / "server" / "src" / "prelude.lua")
    for k, v in vimp_lua(ROOT / "server" / "src" / "prelude_compat.lua").items():
        lua.setdefault(k, v)
    inc = set(re.findall(r'^\{"(\w+)"', (ROOT / "client" / "natives_fivem.inc").read_text(encoding="utf-8"), re.M))
    vi_plain, vi_guide, vi_total = vi_natives()

    def has(name, side):
        s = lua.get(name)
        if s == "shared" or s == side:
            return True
        return side == "client" and name in inc

    o = ["# FiveM compatibility: functions, counted from the code",
         "",
         "Generated by `tools/compat_report.py`. Do not edit by hand: run it again.",
         "The specification is in [FIVEM-COMPAT.md](FIVEM-COMPAT.md).",
         "",
         "## FiveM's own functions (the ones that are not the game's)",
         "",
         "FiveM documents its own functions in `ext/native-decls`. Those for `rdr3` and `ny` are not counted.",
         "Those marked `gta5` depend on GTA V things (timecycles, handling, doors...).",
         "",
         "| Side | Game | In FiveM | In VI:MP | Missing |",
         "|---|---|---|---|---|"]
    groups = collections.defaultdict(list)
    for name, (side, game) in cfx.items():
        if game in ("rdr3", "ny"):
            continue
        groups[(side, game)].append(name)
    missing = {}
    for (side, game), names in sorted(groups.items()):
        sides = ["server", "client"] if side == "shared" else [side]
        ok = [n for n in names if all(has(n, s) for s in sides)]
        miss = sorted(set(names) - set(ok))
        missing[(side, game)] = miss
        label = {"server": "server", "client": "client", "shared": "both"}[side]
        o.append(f"| {label} | {'any' if game == 'any' else game} | {len(names)} | {len(ok)} | {len(miss)} |")
    for key, title in ((("shared", "any"), "on both sides"), (("server", "any"), "on the server"), (("client", "any"), "on the client")):
        o += ["", f"### Missing {title}", "", ", ".join(f"`{n}`" for n in missing[key]) or "None."]
    o += ["", "The missing `gta5` ones are not listed: there are " + str(len(missing[("client", "gta5")]) + len(missing[("server", "gta5")]) + len(missing.get(("shared", "gta5"), [])))
          + " and nearly all need research into the game (see the natives section of the specification)."]

    o += ["", "## Game natives: GTA V (what resources expect) against GTA VI",
          "",
          f"GTA VI has {vi_total} known natives. {len(vi_plain)} have a reviewed name and {len(vi_guide)} have an unreviewed guide name.",
          f"FiveM names {len(v5)} GTA V natives. The table counts how many exist in GTA VI **under the same name**.",
          "The same name does not guarantee the same arguments.",
          "",
          "| GTA V group | Named in FiveM | Same name in VI | % |",
          "|---|---|---|---|"]
    tot, hit = collections.Counter(), collections.Counter()
    for name, ns in v5.items():
        tot[ns] += 1
        if name in vi_plain or name in vi_guide:
            hit[ns] += 1
    for ns in sorted(tot, key=lambda n: -tot[n]):
        o.append(f"| {ns} | {tot[ns]} | {hit[ns]} | {100 * hit[ns] // tot[ns]} |")
    o.append(f"| **Total** | {sum(tot.values())} | {sum(hit.values())} | {100 * sum(hit.values()) // sum(tot.values())} |")

    o += ["", "## The game natives resources use most",
          "",
          f"A list of {len(COMMON)} natives picked by hand from ESX, QBCore, ox and pma-voice.",
          "",
          "| Status | Count |", "|---|---|"]
    st = {}
    for n in COMMON:
        if n in lua:
            st[n] = "provided by VI:MP (Lua)"
        elif n in inc:
            st[n] = "VI native, same name"
        elif n in vi_guide:
            st[n] = "VI native with a guide name (not exposed today)"
        else:
            st[n] = "does not exist under that name"
    for k, c in collections.Counter(st.values()).most_common():
        o.append(f"| {k} | {c} |")
    for k in ("does not exist under that name", "VI native with a guide name (not exposed today)"):
        o += ["", f"### {k[0].upper() + k[1:]}", "", ", ".join(f"`{n}`" for n in COMMON if st[n] == k) or "None."]
    (ROOT / "docs" / "FIVEM-NATIVES.md").write_text("\n".join(o) + "\n", encoding="utf-8")
    print("docs/FIVEM-NATIVES.md written")


main()
