"""Builds with PrestoIDE's CMake / Ninja and clang-cl.

    python Tests/build.py --dsp-only                    test DLL only
    python Tests/build.py --config RelWithDebInfo       for inspecting assembly
    python Tests/build.py --target Lodestone_VST3
    python Tests/build.py --dsp-only --asm forward      disassemble functions whose name contains "forward"
"""
import argparse
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESTO = pathlib.Path(os.environ["LOCALAPPDATA"]) / "Programs/wheatBread1306/PrestoIDE/tools"
CMAKE = PRESTO / "cmake/bin/cmake.exe"
NINJA = PRESTO / "ninja/ninja.exe"
VS = pathlib.Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/18/BuildTools/VC"
LLVM = VS / "Tools/Llvm/x64/bin"


def build_dir(config: str, dsp_only: bool) -> pathlib.Path:
    return ROOT / f"cmake-build-presto-clang-{config.lower()}{'-dsp' if dsp_only else ''}"


def shared_juce(out: pathlib.Path) -> list[str]:
    """Reuses the JUCE checkout of the full build."""
    juce = build_dir("Release", False) / "_deps/juce-src"
    return [f"-DFETCHCONTENT_SOURCE_DIR_JUCE={juce.as_posix()}"] if juce.exists() and juce.parent.parent != out else []


def vs_environment() -> dict[str, str]:
    """Reads the Windows SDK and MSVC paths from vcvars64.bat."""
    bat = VS / "Auxiliary/Build/vcvars64.bat"
    out = subprocess.run(f'cmd /d /s /c ""{bat}" >nul && set"', capture_output=True, text=True, check=True).stdout
    return dict(line.split("=", 1) for line in out.splitlines() if "=" in line)


def main() -> int:
    sys.stdout.reconfigure(errors="replace")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--config", default="Release", choices=["Debug", "Release", "RelWithDebInfo"])
    parser.add_argument("--dsp-only", action="store_true")
    parser.add_argument("--target", action="append", default=[])
    parser.add_argument("--asm", metavar="NAME", help="disassemble the DLL after building (uses RelWithDebInfo)")
    args = parser.parse_args()
    config = "RelWithDebInfo" if args.asm else args.config

    env = vs_environment()
    # JUCE configures its VST3 helper with a separate CMake run: pass on Ninja and clang-cl
    path = next(key for key in env if key.upper() == "PATH")
    env[path] = os.pathsep.join([str(NINJA.parent), str(LLVM), env[path]])
    env["CC"] = env["CXX"] = str(LLVM / "clang-cl.exe")
    out = build_dir(config, args.dsp_only)
    if not (out / "build.ninja").exists():
        clang = (LLVM / "clang-cl.exe").as_posix()
        code = subprocess.run([
            CMAKE, "-S", ROOT, "-B", out, "-G", "Ninja", f"-DCMAKE_BUILD_TYPE={config}",
            f"-DCMAKE_MAKE_PROGRAM={NINJA.as_posix()}", f"-DCMAKE_C_COMPILER={clang}", f"-DCMAKE_CXX_COMPILER={clang}",
            f"-DCMAKE_LINKER={(LLVM / 'lld-link.exe').as_posix()}", f"-DCMAKE_AR={(LLVM / 'llvm-lib.exe').as_posix()}",
            f"-DCMAKE_MT={(LLVM / 'llvm-mt.exe').as_posix()}",
            f"-DLODESTONE_BUILD_PLUGIN={'OFF' if args.dsp_only else 'ON'}", *shared_juce(out)], env=env).returncode
        if code != 0:
            return code

    command = [CMAKE, "--build", out]
    for target in args.target:
        command += ["--target", target]
    code = subprocess.run(command, env=env).returncode
    if code != 0 or not args.asm:
        return code

    # dumpbin: llvm-objdump does not read the PDB
    dumpbin = max((VS / "Tools/MSVC").glob("*/bin/Hostx64/x64/dumpbin.exe"))
    text = subprocess.run([dumpbin, "/nologo", "/disasm:nobytes", out / "LodestoneDsp.dll"],
                          capture_output=True, text=True, encoding="utf-8", errors="replace", check=True).stdout
    wanted = False
    for line in text.splitlines():
        if line and not line[0].isspace():
            wanted = line.endswith(":") and args.asm in line
        if wanted:
            print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
