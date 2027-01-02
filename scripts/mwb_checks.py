"""Offline checks for the MWB runtime overlay. Never load a game DLL into Python."""

import configparser
import itertools
import json
import re
import subprocess
import xml.etree.ElementTree as ET
import zipfile
import zlib
from collections import Counter
from pathlib import Path

import pefile

ROOT = Path(__file__).resolve().parents[1]
DLL = "f4se/plugins/mwb.dll"
VIEWMODEL_DEFAULTS = ("ViewmodelInertia", "WallProximity", "HitReaction")
TUNING = {"ProfileInertia": 1, "ProfileReaction": 1, "ModInertia": 1, "ModStability": 1, "ReduceVanillaMotion": 0}
WHEEL = "interface/mwb_ammoswitchwheel.swf"
SCRIPTS = {"MWB": "Papyrus/Papyrus.cpp", "MWBOModSwitch": "Core/OModSwitch.cpp"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def covers(actual, required, label):
    missing = set(required) - set(actual)
    require(not missing, f"{label} missing: {sorted(missing)}")


def decode(data):
    return data.decode("utf-16" if data.startswith(b"\xff\xfe") else "utf-8-sig")


def source(path):
    return (ROOT / "src" / path).read_text("utf-8-sig")


def read_zip(path):
    files = {}
    with zipfile.ZipFile(path) as archive:
        for entry in archive.infolist():
            if entry.is_dir():
                continue
            name = entry.filename.replace("\\", "/").casefold()
            require(":" not in name and all(p and not p.endswith((" ", ".")) for p in name.split("/")),
                    f"Unsafe ZIP path: {name}")
            require(name not in files, f"Duplicate ZIP path: {name}")
            files[name] = archive.read(entry)  # Reading to EOF checks CRC.
    return files


def official_layout(files):
    xml = ET.fromstring(files["fomod/moduleconfig.xml"])
    require(not any(xml.iter("file")) and xml.find("conditionalFileInstalls") is None,
            "Review the new FOMOD file mapping before packaging")
    folders = {}
    groups = []
    for group in xml.iter("group"):
        require(group.get("type") == "SelectExactlyOne", f"Unsupported FOMOD group: {group.attrib}")
        options = []
        for plugin in group.iter("plugin"):
            entries = list(plugin.iter("folder"))
            if not entries:
                options.append(None)
                continue
            require(len(entries) == 1 and not entries[0].get("destination"),
                    f"Unsupported FOMOD mapping: {plugin.attrib}")
            folder = entries[0].attrib["source"].replace("\\", "/").strip("/").casefold()
            prefix = folder + "/"
            folders[folder] = {k[len(prefix):]: b for k, b in files.items() if k.startswith(prefix)}
            require(folders[folder], f"Empty FOMOD folder: {folder}")
            options.append(folder)
        require(options, "Empty FOMOD group")
        groups.append(options)
    require(groups and groups[0] == ["main files"] and
            len(list(xml.iter("folder"))) == sum(bool(x) for group in groups for x in group),
            "Review the new FOMOD layout before packaging")
    main = folders.pop("main files")
    covers(main, [DLL, "modern weapon behavior.esp", "f4se/plugins/mwb.ini",
                  "f4se/plugins/mwb/tacticalreload.json", "interface/mwb_ammocheck.swf",
                  "interface/mwb_weaponhud.swf", "scripts/mwb.pex", "scripts/source/user/mwb.psc"],
           "Official main files")
    return main, folders, groups[1:]


def viewmodel_defaults(data):
    for section in VIEWMODEL_DEFAULTS:
        pattern = rb"(?m)^\[" + section.encode() + rb"\]\r?\n(?:;[^\n]*\n)*bEnabled=false(?=\r?$)"
        data, count = re.subn(pattern, lambda m: m[0].replace(b"OFF by default", b"ON by default")
                              .replace(b"bEnabled=false", b"bEnabled=true"), data)
        require(count == 1, f"Review official {section} defaults")
    return data


def check_overlay(layout, delta):
    main, folders, groups = layout
    ini = "f4se/plugins/mwb.ini"
    require(delta.get(ini) == viewmodel_defaults(main[ini]), "Unexpected changes to MWB.ini")
    replaced = main.keys() & delta.keys()
    for name in replaced:
        require(name in (DLL, ini, "scripts/mwb.pex", "scripts/source/user/mwb.psc")
                or name.startswith("interface/translations/"), f"Unexpected replacement: {name}")
        require(main[name] != delta[name], f"Unchanged official file: {name}")
    combinations = []
    for selection in itertools.product(*groups):
        base = main.copy()
        for folder in filter(None, selection):
            overlap = delta.keys() & folders[folder].keys()
            require(not overlap, f"Conflicts with {folder}: {sorted(overlap)}")
            base.update(folders[folder])
        combinations.append({"options": selection, "before": len(base), "after": len(base | delta)})
    return {"replaced": sorted(replaced), "added": len(delta) - len(replaced), "fomod": combinations}


def binary_info(data):
    with pefile.PE(data=data, fast_load=True) as pe:
        pe.parse_data_directories([0, 1, 2, 13])
        require(pe.FILE_HEADER.Machine == 0x8664 and pe.is_dll(), "Expected an x64 DLL")
        info = pe.VS_FIXEDFILEINFO[0]
        version = (info.FileVersionMS >> 16, info.FileVersionMS & 65535,
                   info.FileVersionLS >> 16, info.FileVersionLS & 65535)
        exports = {s.name for s in pe.DIRECTORY_ENTRY_EXPORT.symbols if s.name}
        imports = {s.dll.lower() for s in pe.DIRECTORY_ENTRY_IMPORT}
        delayed = {s.dll.lower(): {i.name for i in s.imports}
                   for s in getattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT", [])}
    return version, exports, imports, delayed


def check_dll(main, payload, fusion_exports):
    version, vanilla, _, _ = binary_info(main[DLL])
    actual, exports, imports, delayed = binary_info(payload[DLL])
    require(version == actual, f"MWB.dll version {actual} differs from official {version}")
    tokens = rb"\bMWB_[A-Za-z0-9_]+\b"
    covers(re.findall(tokens, payload[DLL]), re.findall(tokens, main[DLL]), "Upstream MWB identifiers")
    covers(exports, vanilla | {b"F4SEPlugin_Load", b"F4SEPlugin_Query", b"F4SEPlugin_Version",
                               b"MWB_BindFusionHUD_v1", b"MWB_BindFusionHUD_v2",
                               b"MWB_RefreshFusionHUD_v2"}, "MWB exports")
    ff = b"fusionframework.dll"
    require(ff not in imports and ff in delayed, "Fusion Framework must remain a delay import")
    required = delayed[ff] | {b"FusionFramework_TranslationsGeneration"}
    covers(fusion_exports, required, "Fusion Framework exports")
    return {"version": version, "exports": sorted(s.decode() for s in exports),
            "fusion_symbols": len(required)}


def signatures(text, name, defaults=False):
    require(re.search(rf"(?im)^\s*scriptname\s+{name}\b", text), f"Wrong script name: {name}")
    result = {}
    for typ, method, args in re.findall(
            r"(?im)^\s*(?:(\w+)[ \t]+)?function\s+(\w+)\s*\(([^)]*)\)\s+global\s+native\b", text):
        require(method not in result, f"Duplicate native method: {name}.{method}")
        params = []
        for arg in args.lower().split(","):
            if arg.strip():
                params.append("".join((arg if defaults else arg.split("=")[0]).split()))
        result[method] = (typ.lower(), tuple(params))
    require(result, f"No native methods in {name}")
    return result


def check_scripts(main, payload, tool, work):
    functions = {}
    for name, cpp in SCRIPTS.items():
        psc = f"scripts/source/user/{name.lower()}.psc"
        pex = f"scripts/{name.lower()}.pex"
        text = decode(payload[psc])
        methods = signatures(text, name)
        bindings = set(re.findall(rf'BindNativeMethod\(\s*(?:ScriptName|"{name}")\s*,\s*"(\w+)"',
                                  source(cpp)))
        require(bindings == methods.keys(), f"{name} C++/PSC mismatch: {bindings ^ methods.keys()}")
        for method in methods:
            require(method.encode() + b"\0" in payload[DLL], f"Missing DLL symbol string: {method}")
        for label, files in (("official", main), ("fork", payload)):
            if label == "official" and psc not in files and pex not in files:
                continue
            folder = work / label
            folder.mkdir(exist_ok=True)
            path = folder / f"{name}.pex"
            path.write_bytes(files[pex])
            subprocess.run([tool, path, "-p", folder], check=True, timeout=60, cwd=folder)
            compiled = signatures(path.with_suffix(".psc").read_text("utf-8-sig"), name)
            original = decode(files[psc])
            require(compiled == signatures(original, name), f"{label} {name} PEX/PSC mismatch")
            covers(signatures(text, name, True).items(), signatures(original, name, True).items(),
                   f"{name} upstream native signatures")
        functions[name] = sorted(methods)
    return functions


SELECTOR_DEFAULTS = {
    "EnergySelectors": 1, "RecheckSelector": 1, "AmmoSemiOnly": 0, "LowAmmoSemi": 0,
    "LowAmmoRounds": 3, "LowAmmoPercent": 0
}
POSTURE_DEFAULTS = {"ProfileCrouch": 1, "ModCrouch": 1, "ProfileLean": 0}
ENERGY_BARRELS = {
    0x9983B: {0x997C9, 0x1877E8}, 0x1633CC: {0x1633D5, 0x1A75FE}, 0x100AE9: {0x102B5C, 0x19ECC3}
}


def check_settings(main, version):
    ini = configparser.ConfigParser(inline_comment_prefixes=(";",))
    ini.optionxform = str
    ini.read_string(decode(main["f4se/plugins/mwb.ini"]))
    defaults = {(s, k, float({"true": "1", "false": "0"}.get(v, v)))
                for s in ini.sections() for k, v in ini.items(s)}
    settings = {(s, k, float(v.rstrip("f"))) for s, k, v in re.findall(
        r'\{\s*"(\w+)",\s*"(\w+)",\s*(?:true|false),\s*([^,]+),', source("Settings/Settings.cpp"))}
    covers(settings, defaults, "Overlay INI settings/defaults")
    covers(defaults, {(s, "bEnabled", 1) for s in VIEWMODEL_DEFAULTS}, "Viewmodel defaults")
    covers(settings, {("ViewmodelTuning", "b" + k, v) for k, v in TUNING.items()}, "Tuning defaults")
    panel = source("Panel/Panel.cpp")
    options = set(re.findall(r'Option::(\w+), "', panel))
    require(len(settings) == len(options) >= 46, "Check MWB settings and panel options")
    ballistics = {"QuickMagazine": 1, "AmmoOverpenetration": 1, "PiercingReceiver": 0,
                  "AmmoRicochet": 0, "ArrowInstantHit": 0}
    covers(settings, {("Ballistics", "b" + k, v) for k, v in ballistics.items()}, "Ballistics defaults")
    covers(options, ballistics, "Ballistics panel controls")
    covers(options, TUNING, "Viewmodel panel controls")
    covers(options, {*SELECTOR_DEFAULTS, *POSTURE_DEFAULTS, "ModeHUD"}, "Weapon mode and posture controls")
    covers(settings, {("ViewmodelTuning", "b" + k, v) for k, v in POSTURE_DEFAULTS.items()}, "Posture defaults")
    covers(settings, {("FireModeSwitch", ("i" if k in ("LowAmmoRounds", "LowAmmoPercent") else "b") + k, v)
                      for k, v in SELECTOR_DEFAULTS.items()}, "Selector defaults")
    covers(settings, {("WeaponMode", "bModeHUD", 1)}, "Weapon mode HUD")
    pattern = r'"mwb\.([a-z-]+)"'
    keys = set(re.findall(pattern, panel + source("Panel/OverlayPage.cpp")))
    fusion = source("Panel/FusionSettings.inl")
    require(keys == set(re.findall(pattern, fusion)) and len(keys) >= 11, "Hotkey providers differ")
    covers(keys, {"lean-left", "lean-right", "switch-fire-mode"}, "Weapon mode and lean hotkeys")
    require("W::NavigationItem(" in fusion, "Fusion sidebar navigation missing")
    require(f'.settingsVersion = "{version}"' in fusion, "Update Fusion settingsVersion for this release")
    return {"official": len(defaults), "options": len(options), "hotkeys": sorted(keys)}


def check_fire_modes(payload):
    # Compare the local form IDs with the shipped ESP before accepting the built-in rules.
    esp = payload["modern weapon behavior.esp"]
    records = {0x800: (b"KYWD", b"ap_MWB_FireMode"),
               0x801: (b"OMOD", b"MWB_FireModeAuto"),
               0x802: (b"OMOD", b"MWB_FireModeSingle")}
    for key, (tag, editor_id) in records.items():
        # Uncompressed FO4 record header followed by the EDID subrecord.
        offset = esp.find(editor_id + b"\0") - 30
        require(offset >= 0 and esp[offset:offset+4] == tag and
                esp[offset+24:offset+28] == b"EDID", f"Review official ESP record {editor_id}")
        local_id = int.from_bytes(esp[offset+12:offset+16], "little") & 0xffffff
        require(key == local_id, f"Official ESP form changed: {editor_id}")
    config = source("Config/WeaponConfig.cpp")
    require("ConvertSelector(" in config and '"fireModeSwitch", &T::FireModeSwitch' in config,
            "Check legacy fire mode conversion")
    for key in (0x801, 0x802):
        require(f"Modern Weapon Behavior.esp|0x{key:08X}" in config, "Check legacy selector OMODs")


def check_ballistics(configs, ammo):
    entries = [e for c in configs for e in c.get("entries", [])]
    for flag, required in {
        "quickMagazine": {("Fallout4.esm", "dn_HasMag_Quick")},
        "piercingReceiver": {("Fallout4.esm", f"dn_HasReceiver_ArmorPiercing{i}") for i in (1, 2)},
        "optionalInstantHit": {("Fallout4.esm", "0x000FE268"), ("DLCCoast.esm", "0x00010B81")},
    }.items():
        covers({(e.get("plugin"), e.get("keyword") or e.get("weapon")) for e in entries if e.get(flag) is True},
               required, flag)
    for a in ammo:
        require(all(isinstance(a.get(k, False), bool) for k in ("overpenetration", "ricochet", "semiAutoOnly")),
                f"Invalid ballistic flag on {a['ammo']}")
    def enabled(key):
        return {int(a["omod"]["formId"], 16) & 0xFFFFFF for a in ammo
                if a.get(key) and a["omod"]["plugin"] == "MunitionsReloaded.esp"}

    penetrating, bouncing = enabled("overpenetration"), enabled("ricochet")
    covers(penetrating, {0x44D79, 0xB3E0F, 0x2F7C1, 0x2F7C9, 0x33C1E, 0x38072, 0x2F7C3, 0xDE97D, 0xCD80B,
                         0x26F0E, 0xCD80F, 0x21AA54, 0xE2DD4, 0x25AB64, 0x151E51, 0xD1C65, 0xD1C6D, 0xDE973},
           "AP ammo OMODs")
    covers(bouncing, {0x4C62, 0xB8265, 0x51A75, 0x1CDC31}, "Slug OMODs")
    restricted = [a for a in ammo if a.get("semiAutoOnly")]
    require(len(restricted) >= 39 and all(a.get("semiAutoOnly", False) ==
            (a["icon"] in ("explosive", "subsonic") or a.get("ricochet", False)) for a in ammo),
            "Check semi-automatic ammo profile defaults")
    return {"overpenetration": len(penetrating), "ricochet": len(bouncing), "semi_only": len(restricted)}


def check_viewmodel(payload, configs):
    name = "f4se/plugins/mwb/vanilla_viewmodel.json"
    require(name in payload, "Missing Vanilla_Viewmodel.json")
    weapons, slots = set(), {}
    for entry in json.loads(decode(payload[name]))["entries"]:
        rule = entry["viewmodelTuning"]
        require(0.25 <= rule["weight"] <= 4 and 0 <= rule["strength"] <= 4, f"Invalid tuning: {entry}")
        if "weapon" in entry:
            key = (entry["plugin"].lower(), int(entry["weapon"], 16) & 0xffffff)
            require(key not in weapons and "slot" not in rule and "keyword" not in entry, f"Invalid weapon: {entry}")
            require(0 < rule["crouch"] <= 1 and 0.1 <= rule["lean"] <= 1, f"Invalid posture: {entry}")
            weapons.add(key)
        else:
            if rule["slot"] in ("barrel", "muzzle"):
                require(0 < rule["crouchScale"] <= 2, f"Invalid crouch modifier: {entry}")
            group = slots.setdefault(rule["slot"], [])
            require(entry["keyword"] not in group, f"Duplicate modifier: {entry}")
            group.append(entry["keyword"])
    modes = {(e["plugin"].lower(), int(e["weapon"], 16) & 0xffffff)
             for c in configs for e in c.get("entries", []) if e.get("weaponModeSwitch", {}).get("fireSelector") and "weapon" in e}
    covers(weapons, modes, "Missing fire mode weapon profiles")
    require(len(weapons) >= 34 and set(slots) == {"barrel", "muzzle", "magazine", "grip"}, "Incomplete tuning")
    for slot, special, generic in (("grip", "dn_HasGrip_StockMarksmans", "dn_HasGrip_Rifle"),
                                   ("magazine", "dn_HasMag_ExtraLarge", "dn_HasMag_Large")):
        require(slots[slot].index(special) < slots[slot].index(generic), f"Check {slot} priority")
    return {"weapons": len(weapons), "keywords": {k: len(v) for k, v in slots.items()}}


def check_assets(payload):
    check_fire_modes(payload)
    raw = {}
    for name, data in payload.items():
        if name.endswith(".swf"):
            require(data[:3] in (b"CWS", b"FWS"), f"Unsupported SWF: {name}")
            body = zlib.decompress(data[8:]) if data[:3] == b"CWS" else data[8:]
            require(len(body) + 8 == int.from_bytes(data[4:8], "little"), f"Invalid SWF size: {name}")
            raw[name] = body
    configs = [json.loads(decode(b)) for n, b in payload.items()
               if n.startswith("f4se/plugins/mwb/") and n.endswith(".json")]
    profiles = [p for c in configs for p in c.get("ammoSwitchProfiles", [])]
    ammo = [a for p in profiles for a in p["ammoTypes"]]
    modes = [e for c in configs for e in c.get("entries", [])
             if e.get("weaponModeSwitch", {}).get("fireSelector")]
    require(len(profiles) == len({p["id"] for p in profiles}) >= 61 and len(ammo) >= 237 and len(modes) >= 11,
            "Check missing or duplicate ammo profiles, ammo types and fire mode rules")
    seen = set()
    for entry in modes:
        rule = entry["weaponModeSwitch"]
        weapon = (entry["plugin"].lower(), int(entry["weapon"], 16))
        require(weapon not in seen, f"Duplicate selector: {weapon}")
        seen.add(weapon)
        parts = [mode["parts"] for mode in rule["modes"]]
        require(rule.get("animation") is False and parts == [
            ["Modern Weapon Behavior.esp|0x00000802"], ["Modern Weapon Behavior.esp|0x00000801"]
        ], f"Invalid vanilla selector: {rule}")
        receivers = rule["requiresAnyOMods"]
        refs = {(r["plugin"].lower(), int(r["formId"], 16)) for r in receivers}
        require(len(refs) == len(receivers), f"Duplicate receiver filters: {rule}")
        if rule.get("energyBarrel"):
            require(weapon[0] == "fallout4.esm" and weapon[1] in ENERGY_BARRELS and
                    refs == {("fallout4.esm", ref) for ref in ENERGY_BARRELS[weapon[1]]}, f"Wrong barrels: {entry}")
        else:
            require(len(refs) >= 6 and weapon[1] not in ENERGY_BARRELS, f"Missing receiver filters: {rule}")
    covers(seen, {("fallout4.esm", w) for w in ENERGY_BARRELS}, "Missing energy selectors")
    profiles_by_id = [p["id"] for c in configs for p in c.get("omodSwitchProfiles", [])]
    groups = set(profiles_by_id)
    require(len(groups) == len(profiles_by_id) >= 2, "Missing or duplicate OMOD profiles")
    covers(groups, {p for c in configs for e in c.get("entries", []) for p in e.get("omodSwitchProfiles", [])},
           "OMOD profiles")
    ballistics = check_ballistics(configs, ammo)
    icons = {p["icon"] for p in profiles + ammo}
    symbols = {s.decode() for s in re.findall(rb"AmmoIcon_(\w+)", raw[WHEEL])}
    aliases = {"ap": "armor_piercing", "hollowPoint": "hollow_point", "energy": "energy_ammo"}
    covers(symbols, {aliases.get(k, k) for k in icons}, "Ammo wheel icons")
    keys = {k.decode() for b in raw.values() for k in re.findall(rb"\$MWB_\w+", b)}
    keys.update(re.findall(r"\$MWB_AmmoDamage_\w+", source("Core/OModSwitch.cpp")))
    return keys, {"viewmodel": check_viewmodel(payload, configs), "ballistics": ballistics, "json": len(configs), "profiles": len(profiles), "ammo": len(ammo),
                  "fire_modes": len(modes), "icons": sorted(icons), "swf": sorted(raw)}


def table(data, name):
    rows = decode(data).splitlines()
    values = {}
    for line in rows:
        key, sep, value = line.partition("\t")
        require(sep and key.startswith("$") and value.strip() and key not in values,
                f"Invalid or duplicate translation: {name} {key}")
        values[key] = value
    return values


def check_translations(main, payload, swf_keys):
    settings = "f4se/plugins/mwbsettings"
    hud = "f4se/plugins/modernweaponbehavior"
    dmui = "interface/translations/lubucake.modern-weapon-behavior"
    fallback = "interface/translations/modern weapon behavior"
    counts = {}
    english = {}
    for prefix, minimum in ((settings, 486), (hud, 16), (dmui, 479), (fallback, 153)):
        langs = ("en", "cn", "zhhans") if prefix in (settings, hud) else ("en", "cn")
        for lang in langs:
            name = f"{prefix}_{lang}.txt"
            data = payload[name]
            if prefix != dmui:
                require(data.startswith(b"\xff\xfe"), f"Expected UTF-16 LE: {name}")
            values = table(data, name)
            if name in main:
                official = table(main[name], name)
                covers(values, official, name)
                if lang == "en":
                    covers(values.items(), official.items(), f"Changed upstream English in {name}")
            if lang == "en":
                english[prefix] = values
                require(not any(re.search("[一-鿿]", v) for v in values.values()), f"Chinese in {name}")
            en = english[prefix]
            require(values.keys() == en.keys() and len(values) >= minimum, f"Translation keys: {name}")
            for key, value in values.items():
                require(value.count("{}") == en[key].count("{}"), f"Placeholder: {name} {key}")
            counts[name] = len(values)
    require(not any(re.search("[伤冻辐数弹药换选择松开过满]", v) for v in
                    table(payload[hud + "_cn.txt"], hud).values()), "Check traditional Chinese HUD")
    panel = "\n".join(p.read_text("utf-8-sig") for p in (ROOT / "src/Panel").glob("*.*")
                      if p.suffix in (".cpp", ".h", ".inl"))
    keys = set(re.findall(r'(?:Tr|Loc)\(\s*"(\w+)"', panel))
    changes = Counter(re.findall(r'\{ "([0-9.]+)", ".*" \}', source("Panel/ChangelogText.h")))
    for version, count in changes.items():
        keys.update(f"Change_{version}_{i+1}" for i in range(count))
    covers(english[settings], {"$MWBSettings_" + k for k in keys}, "Fusion settings text")
    covers(english[dmui], {"$MWB_" + k for k in keys if k.startswith(("Page_Ballistics", "Group_Ballistic",
           "Option_QuickMagazine", "Option_AmmoOverpenetration", "Option_PiercingReceiver",
           "Option_AmmoRicochet", "Option_ArrowInstantHit", "Source_AmmoProfile"))}, "DMUI ballistics text")
    tuning = {"Group_ViewmodelTuning"} | {"Option_" + k + suffix for k in TUNING for suffix in ("", "_Info")}
    covers(english[dmui], {"$MWB_" + k for k in tuning}, "DMUI viewmodel text")
    mode_keys = {"Hotkey_SwitchWeaponMode", "Hotkey_LeanLeft", "Hotkey_LeanRight",
                 "Feature_WeaponModeSwitch", "Feature_BlockReload", "Feature_WeaponGraphEvents"}
    covers(english[dmui], {"$MWB_" + k for k in mode_keys}, "DMUI weapon mode and lean text")
    extra = {"Option_" + k + suffix for k in (*SELECTOR_DEFAULTS, *POSTURE_DEFAULTS, "ModeHUD") for suffix in ("", "_Info")}
    extra.update(re.findall(r'(?:Loc|Tr)\("(Mode_\w+)"', source("Weapon/WeaponMode.cpp")))
    for prefix, key in ((dmui, "$MWB_"), (settings, "$MWBSettings_")):
        covers(english[prefix], {key + k for k in extra}, "Weapon mode and posture text")
    covers(english[fallback], swf_keys, "Scaleform text")
    return counts
