
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "SOURCE"
CORE = (
    "Process.cpp", "ProcessManager.cpp", "Instruction.cpp",
    "InstructionExecutor.cpp", "InstructionGenerator.cpp", "Scheduler.cpp",
    "config.cpp", "ReportManager.cpp", "BackingStore.cpp", "MemoryManager.cpp",
)

with tempfile.TemporaryDirectory(prefix="csopesy-member1-") as temporary:
    run_dir = Path(temporary)
    config_path = run_dir / "config.txt"
    config = (SOURCE / "config.txt").read_text()
    flags = [os.environ.get("CXX", "g++"), "-std=c++17", "-pthread",
             "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-I", str(SOURCE)]
    extension = ".exe" if os.name == "nt" else ""
    executable = run_dir / ("CSOPESY" + extension)
    compiled_objects = {}
    for file in sorted(SOURCE.glob("*.cpp")):
        obj = run_dir / (file.stem + ".o")
        subprocess.run([*flags, "-c", str(file), "-o", str(obj)], check=True)
        compiled_objects[file.name] = str(obj)
    subprocess.run([*flags, *compiled_objects.values(), "-o", str(executable)], check=True)
    print("PASS C++17 build with warnings treated as errors")

    def run(commands, settings=config):
        config_path.write_text(settings)
        result = subprocess.run(
            [str(executable)], input=commands, cwd=run_dir, text=True,
            capture_output=True, check=True, timeout=5,
        )
        assert not result.stderr, result.stderr
        return result.stdout

    def contains(output, *fragments):
        for fragment in fragments:
            assert fragment in output, (fragment, output)

    contains(run("vmstat\ninitialize\ninitialize\nvmstat\nexit\n"),
             "System is not initialized.", "System initialized successfully!",
             "System is already initialized.", "Total CPU ticks:",
             "Pages paged in: 0")
    contains(run("exit\n"), "emulator shutting down")
    for settings, expected in [
        (config.replace("mem-per-frame 256\n", ""), "Missing configuration setting: mem-per-frame"),
        (config.replace("mem-per-frame 256", "mem-per-frame 100"), "must be a power of two"),
        (config.replace("max-overall-mem 16384", "max-overall-mem 64"), "Incompatible memory configuration"),
        (config.replace("min-mem-per-proc 256", "min-mem-per-proc 4096"), "Incompatible memory configuration"),
        (config.replace("num-cpu 4", "num-cpu 4x"), "num-cpu must be between"),
    ]:
        result = run("initialize\nprocess-smi\nexit\n", settings)
        contains(result, "Initialization failed", expected, "System is not initialized.")
    print("PASS initialization, settings validation, and command gate")

    output = run(
        'initialize\nscreen -s bad 65\nscreen -s bad 65537\n'
        'screen -s alpha 65536\nexit\nscreen -s tiny 64\nexit\n'
        'screen -s alpha 256\nscreen -r alpha\nexit\n'
        'screen -r missing\nprocess-smi\nscreen -ls\nreport-util\n'
        'scheduler-start\nscheduler-stop\nexit\n',
        settings=config.replace("min-mem-per-proc 256", "min-mem-per-proc 64")
                     .replace("max-mem-per-proc 2048", "max-mem-per-proc 65536"),
    )
    contains(output, "Virtual memory: 65536 bytes", "Virtual memory: 64 bytes",
             "Process missing not found.", "name may already exist",
             "========== process-smi", "Report generated at csopesy-log.txt",
             "Automatic process generation started.", "Automatic process generation stopped.")
    assert output.count("invalid memory allocation") == 2
    assert output.count("Process name: alpha") == 2
    contains((run_dir / "csopesy-log.txt").read_text(), "alpha", "tiny")
    print("PASS creation size limits, duplicate name, reattachment, reporting, batch controls")

    fifty = "; ".join(["SLEEP 1"] * 50)
    output = run(
        'initialize\nscreen -c empty 256 ""\n'
        f'screen -c rejected 256 "{fifty}; SLEEP 1"\n'
        f'screen -c fifty 256 "{fifty}"\nexit\n'
        'screen -c single 256 "PRINT(\\"one; statement\\")"\nexit\n'
        'screen -c bad 256 "ADD a 1"\nscreen -r rejected\nexit\n'
    )
    assert output.count("invalid command") == 3, output
    contains(output, "Lines of code: 50", "Lines of code: 1", "Process rejected not found.")
    shutil.copyfile(SOURCE / "config.txt", config_path)
    with subprocess.Popen(
        [str(executable)], cwd=run_dir, text=True, stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
    ) as emulator:
        emulator.stdin.write(
            'initialize\nscreen -c calc 256 '
            '"DECLARE a 10; ADD a a 5; PRINT("Result; value: " + a)"\n'
        )
        emulator.stdin.flush()
        time.sleep(0.45)
        stdout, stderr = emulator.communicate("process-smi\nexit\nscreen -r calc\nexit\n", timeout=5)
        assert emulator.returncode == 0 and not stderr, stderr
        contains(stdout, "Result; value: 15", "Finished!", "Process calc not found.")
    print("PASS custom program payload, 1/50/51 instructions, execution, and finished process lookup")

    # The address 0x7f spans two 64-byte pages; only one frame fits.
    settings = config.replace("max-overall-mem 16384", "max-overall-mem 64")
    config_path.write_text(settings.replace("mem-per-frame 256", "mem-per-frame 64"))
    with subprocess.Popen(
        [str(executable)], cwd=run_dir, text=True, stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
    ) as emulator:
        emulator.stdin.write(
            'initialize\nscreen -c invalid 256 "READ x nope"\nscreen -r invalid\n'
            'screen -c bad 256 "WRITE 0xff 8"\nexit\n'
            'screen -c calc 256 "DECLARE a 10; ADD a a 5; WRITE 0x7f a; '
            'READ b 0x7f; PRINT(\"Result: \" + b)"\n'
        )
        emulator.stdin.flush()
        time.sleep(0.45)
        stdout, stderr = emulator.communicate(
            "process-smi\nexit\nscreen -r bad\nvmstat\nexit\n", timeout=5)
        assert emulator.returncode == 0 and not stderr, stderr
        contains(stdout, "invalid command", "Process invalid not found.",
                 "Result: 15", "0xFF invalid.", "Used memory: 0 bytes")
    print("PASS CLI one-frame READ/WRITE, invalid syntax, fault lookup and cleanup")

    fixtures = run_dir / ("fixtures" + extension)
    subprocess.run(
        [*flags, str(ROOT / "tests" / "IntegrationFixtures.cpp"),
         str(compiled_objects["ScreenManager.cpp"]),
         *(compiled_objects[name] for name in CORE), "-o", str(fixtures)],
        check=True,
    )
    subprocess.run([str(fixtures)], check=True)

    member3 = run_dir / ("member3" + extension)
    subprocess.run(
        [*flags, str(ROOT / "tests" / "SchedulerInstructionTests.cpp"),
         str(compiled_objects["CustomProgram.cpp"]),
         *(compiled_objects[name] for name in CORE), "-o", str(member3)],
        check=True,
    )
    subprocess.run([str(member3)], cwd=run_dir, check=True)
