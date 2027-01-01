"""Build or verify a Fallout 4 MWB incremental overlay against an official FOMOD."""

import argparse
import csv
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import tomllib
import zipfile
from datetime import datetime
from pathlib import Path

try:
    import mwb_checks as checks
except ModuleNotFoundError as exc:
    if exc.name != "pefile":
        raise
    sys.exit("Install pefile with python -m pip install pefile")
from mwb_checks import DLL, ROOT, SCRIPTS, require

BUILD = Path("build/windows/x64/releasedbg")
PLUGIN = "F4SE/Plugins/MWB.dll"
LOCAL = ROOT / "mwb-package.local.toml"


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, timeout=60).decode("utf-8").strip()


def digest(data):
    return hashlib.sha256(data).hexdigest().upper()


def file_hash(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest().upper()


def one(paths, label):
    hits = list(paths)
    require(len(hits) == 1, f"Expected one {label}, got {hits}")
    return hits[0]


def path_for(value):
    path = Path(os.path.expandvars(value)).expanduser()
    return (ROOT / path).resolve()


def tool(config, key, filename):
    value = config.get(key) or shutil.which(filename)
    require(value and path_for(value).is_file(), f"Set {key} in {LOCAL} or add {filename} to PATH")
    return path_for(value)


def project_version(ref=None):
    lua = git("show", f"{ref}:xmake.lua") if ref else (ROOT / "xmake.lua").read_text("utf-8")
    match = re.search(r'^set_version\("(\d+\.\d+(?:\.\d+)?)"\)', lua, re.M)
    require(match, "Expected set_version in xmake.lua")
    parts = [int(p) for p in match[1].split(".")]
    return tuple(parts + [0] * (4 - len(parts)))


def inputs(args, config, version):
    downloads = path_for(config.get("downloads", "."))
    official = args.official or one(downloads.glob(f"Modern Weapon Behavior 109700 {version} *.zip"),
                                   "MWB release (or pass --official)")
    fusion = args.fusion or one(downloads.glob(config.get("fusion_pattern", "Fusion Framework *.zip")),
                               "Fusion Framework release (or pass --fusion)")
    checksum = file_hash(official)
    expected = args.official_sha256 or config.get("official_sha256", {}).get(version)
    if expected:
        require(checksum == expected.upper(), f"Official SHA-256 mismatch: {checksum}")
    layout = checks.official_layout(checks.read_zip(official))
    actual = checks.binary_info(layout[0][DLL])[0]
    require(actual == project_version(), f"Official DLL {actual} differs from xmake.lua {project_version()}")
    if fusion.suffix.lower() == ".zip":
        files = checks.read_zip(fusion)
        binary = one((b for n, b in files.items() if n.split("/")[-1] == "fusionframework.dll"),
                     "FusionFramework.dll")
    else:
        binary = fusion.read_bytes()
    return layout, checks.binary_info(binary)[1], {
        "official": official.name, "official_sha256": checksum, "fusion": fusion.name,
        "fusion_dll_sha256": digest(binary)}


def check_upstream(version, ref):
    ref = ref or git("log", "-1", "--format=%H", f"--grep=^nexus {re.escape(version)} release$")
    require(ref, "Cannot find the matching release commit. Pass --upstream <commit> after merging it.")
    commit = git("rev-parse", "--verify", "--end-of-options", f"{ref}^{{commit}}")
    require(git("merge-base", "HEAD", commit) == commit, f"Upstream {commit} is not merged into HEAD")
    require(project_version(commit) == project_version(), f"Wrong upstream version: {commit}")

    def upstream(path):
        return git("show", f"{commit}:src/{path}")

    pattern = r'"(\w+)"\s*,\s*&T::\w+'
    path = "Config/WeaponConfig.cpp"
    fields = re.findall(pattern, upstream(path))
    checks.covers(re.findall(pattern, checks.source(path)), fields, "Upstream JSON fields")
    for path in ("Panel/Panel.cpp", "Panel/OverlayPage.cpp"):
        current, previous = checks.source(path), upstream(path)
        for pattern in (r'"mwb\.([a-z-]+)"', r'Option::(\w+), "'):
            checks.covers(re.findall(pattern, current), re.findall(pattern, previous), path)
    return commit


def source_hash():
    files = git("ls-files", "-z", "--cached", "--others", "--exclude-standard",
                "--", "src", "xmake.lua").rstrip("\0").split("\0")
    return digest("\n".join(f"{path} {file_hash(ROOT / path)}" for path in sorted(files)).encode())


def build(config, scripts):
    compiler = tool(config, "compiler", "PapyrusCompiler.exe")
    base = path_for(config["papyrus_base"]) if "papyrus_base" in config else (
        compiler.parents[1] / "Data/Scripts/Source/Base")
    flags = base / "Institute_Papyrus_Flags.flg"
    for file in (flags, base / "Actor.psc", base / "ObjectMod.psc"):
        require(file.is_file(), f"Missing {file}. Set papyrus_base in {LOCAL}")
    env = os.environ.copy()
    framework = path_for(env.get("FUSIONFRAMEWORK_DIR") or config.get("framework", "lib/FusionFramework"))
    libs = path_for(env.get("FUSIONFRAMEWORK_LIBDIR") or config.get("framework_lib", framework / BUILD))
    common = path_for(env.get("COMMONLIBF4_PATH") or "lib/commonlibf4")
    for item in (framework / "include/fusionui/Keybindings.h", libs / "FusionFramework.lib",
                 common / "include", common / "lib"):
        require(item.exists(), f"Missing build input: {item}")
    if not env.get("COMMONLIBF4_PATH"):
        status = git("submodule", "status", "lib/commonlibf4")
        require(status and status[0] not in "-+U", f"Check lib/commonlibf4 submodule: {status}")
    env.update(FUSIONFRAMEWORK_DIR=str(framework), FUSIONFRAMEWORK_LIBDIR=str(libs))
    for cmd in (["xmake", "f", "-y", "-p", "windows", "-a", "x64", "-m", "releasedbg"],
                ["xmake", "build", "-y", "-j", "2", "MWB"]):
        print(" ".join(cmd), flush=True)
        subprocess.run(cmd, cwd=ROOT, env=env, check=True, timeout=900)
    binaries = {PLUGIN: (ROOT / BUILD / "MWB.dll").read_bytes()}
    src = ROOT / "papyrus/Source/User"
    for name in SCRIPTS:
        subprocess.run([compiler, src / f"{name}.psc", f"-flags={flags}", f"-import={src};{base}",
                        f"-output={scripts}", "-optimize", "-release", "-final"],
                       cwd=scripts, check=True, timeout=120)
        binaries[f"Scripts/{name}.pex"] = (scripts / f"{name}.pex").read_bytes()
    return binaries


def assets():
    untracked = git("ls-files", "--others", "--exclude-standard", "--", "data", "papyrus/Source/User")
    require(not untracked, f"Review untracked runtime files before packaging:\n{untracked}")
    result = {}
    for path in git("ls-files", "-z", "--", "data", "papyrus/Source/User").rstrip("\0").split("\0"):
        name = path.removeprefix("data/").replace("papyrus/Source/User/", "Scripts/Source/User/")
        require(re.fullmatch(r"F4SE/Plugins/MWB/[^/]+\.json|F4SE/Plugins/[^/]+\.txt|"
                             r"Interface/Translations/[^/]+\.txt|Interface/MWB_AmmoSwitchWheel\.swf|"
                             r"Scripts/Source/User/[^/]+\.psc", name), f"Review new runtime asset: {path}")
        result[name] = (ROOT / path).read_bytes()
    scripts = {Path(n).stem for n in result if n.endswith(".psc")}
    require(scripts == SCRIPTS.keys(), f"Review Papyrus bindings for: {scripts}")
    return result


def write_zip(path, files):
    with zipfile.ZipFile(path, "x") as archive:
        for name, data in sorted(files.items()):
            archive.writestr(zipfile.ZipInfo(name), data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)


def verify(path, layout, exports, expected, champollion, work, report):
    main = layout[0]
    files = checks.read_zip(path)
    names = {PLUGIN, *(f"Scripts/{n}.pex" for n in SCRIPTS)} | expected.keys()
    actual = {n.casefold() for n in names}
    require(actual == files.keys(), f"Unexpected/missing paths: {sorted(actual ^ files.keys())}")
    for name, data in expected.items():
        actual_data = files[name.casefold()]
        if name.endswith(".psc"):
            actual_data = actual_data.replace(b"\r\n", b"\n")
            data = data.replace(b"\r\n", b"\n")
        require(actual_data == data, f"Content mismatch: {name}")
    report["overlay"] = checks.check_overlay(layout, files)
    payload = main | files
    report["dll"] = checks.check_dll(main, payload, exports)
    report["papyrus"] = checks.check_scripts(main, payload, champollion, work)
    report["settings"] = checks.check_settings(payload, report["version"])
    swf_keys, report["assets"] = checks.check_assets(payload)
    report["translations"] = checks.check_translations(main, payload, swf_keys)
    report["files"] = len(files)
    report["zip_sha256"] = file_hash(path)
    report["dll_sha256"] = digest(files[DLL])
    return files


def write_report(out, report, main, files):
    lines = [f"{digest(b)}  {name}" for name, b in sorted(files.items())]
    (out / "MANIFEST.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    with (out / "overlay.csv").open("w", encoding="utf-8-sig", newline="") as stream:
        rows = csv.writer(stream)
        rows.writerow(["path", "action", "official_sha256", "merged_sha256"])
        for name, data in sorted((main | files).items()):
            action = "keep" if name not in files else "replace" if name in main else "add"
            rows.writerow([name, action, digest(main[name]) if name in main else "", digest(data)])
    (out / "results.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--config", type=Path, help="Machine-specific TOML, paths relative to repository")
    cli.add_argument("--official", type=Path, help="Official MWB ZIP")
    cli.add_argument("--official-sha256", help="Expected official archive SHA-256")
    cli.add_argument("--upstream", help="Merged upstream release commit (default: nexus VERSION release)")
    cli.add_argument("--fusion", type=Path, help="Fusion Framework release ZIP or DLL")
    cli.add_argument("--out", type=Path, help="Parent directory for a new, unique output folder")
    cli.add_argument("--verify", type=Path, metavar="ZIP", help="Verify an existing overlay without building")
    args = cli.parse_args()
    cfg = args.config or LOCAL
    config = tomllib.loads(cfg.read_text("utf-8-sig")) if args.config or cfg.exists() else {}
    version = ".".join(map(str, project_version()[:3])).removesuffix(".0")
    head = git("rev-parse", "HEAD")
    report = {"commit": head, "branch": git("branch", "--show-current"),
              "status": git("status", "--porcelain"), "version": version,
              "mode": "verify" if args.verify else "build"}
    report["upstream"] = check_upstream(version, args.upstream)
    report["source_sha256"] = source_hash()
    champollion = tool(config, "champollion", "Champollion.exe")
    layout, exports, metadata = inputs(args, config, version)
    report.update(metadata)
    parent = args.out or path_for(config.get("output_root", tempfile.gettempdir()))
    parent.mkdir(parents=True, exist_ok=True)
    prefix = datetime.now().strftime("%Y%m%d-%H%M%S") + f"-mwb-{version}-{report['mode']}-"
    out = Path(tempfile.mkdtemp(prefix=prefix, dir=parent)).resolve()
    print(f"Output: {out}", flush=True)
    project = assets()
    main_files = layout[0]
    expected = {k: b for k, b in project.items() if b != main_files.get(k.casefold())}
    expected["F4SE/Plugins/MWB.ini"] = checks.viewmodel_defaults(main_files["f4se/plugins/mwb.ini"])
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        work = Path(tmp)
        if args.verify:
            path = args.verify.resolve()
            sidecar = path.with_suffix(".zip.sha256")
            if sidecar.is_file():
                hashes = sidecar.read_text("utf-8-sig").split()
                require(hashes and file_hash(path) == hashes[0].upper(), "ZIP checksum mismatch")
        else:
            expected.update(build(config, work))
            path = work / f"MWB-{version}-Fork-{head[:7]}-Incremental.zip"
            write_zip(path, expected)
        report["zip"] = path.name
        files = verify(path, layout, exports, expected, champollion, work, report)
        require(head == git("rev-parse", "HEAD") and project == assets() and
                report["source_sha256"] == source_hash(), "Checkout changed during packaging")
        write_report(out, report, main_files, files)
        if not args.verify:
            (out / (path.name + ".sha256")).write_text(f"{report['zip_sha256']}  {path.name}\n", encoding="ascii")
            path = path.rename(out / path.name)
    print(f"PASS: {path} ({len(files)} files, {len(report['overlay']['fomod'])} FOMOD combinations)")
    print(f"SHA-256: {report['zip_sha256']}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError, zipfile.BadZipFile) as exc:
        sys.exit(f"MWB packaging failed: {exc}")
