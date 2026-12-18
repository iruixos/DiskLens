"""Measure a fixed local fixture with and without synthetic metadata latency."""
from pathlib import Path
import statistics
import subprocess
import tempfile

BUILD = Path(__file__).resolve().parents[1] / "build"
PROFILES = ("Eco", "Balanced", "Performance", "Custom")


def main():
    # Set TMPDIR to a writable folder on a test filesystem to compare devices.
    with tempfile.TemporaryDirectory(prefix="disklens-profiles-") as work:
        fixture = Path(work) / "Fixture"
        fixture.mkdir()
        for i in range(64):
            directory = fixture / str(i)
            directory.mkdir()
            for j in range(128):
                (directory / str(j)).touch()
        expected = None
        print("Three runs per profile, Custom uses nice +17 and 8 ms breaks.")
        for delay in (0, 60):
            print(f"\nExtra delay per statx call {delay} µs")
            results = {name: [] for name in PROFILES}
            # Rotate the order. Every scan starts in a separate process so
            # peak memory and worker scheduling are independent.
            for trial in range(3):
                for offset in range(4):
                    index = (trial + offset) % 4
                    row = subprocess.check_output([BUILD / "profile-benchmark", str(index), str(delay)],
                                                  cwd=work, text=True, timeout=60)
                    data = [float(v) for v in row.split()]
                    assert len(data) == 7 and data[3] >= 8192
                    if expected is None:
                        expected = data[3]
                    assert data[3] == expected
                    results[PROFILES[index]].append(data)
            print("Profile          ms   CPU ms   max gap ms   RSS KiB   statx   statx/s   input blocks   nice")
            for name, rows in results.items():
                times, gaps, memory, calls, blocks, cpu, priority = zip(*rows)
                ms = statistics.median(times)
                print(f"{name:12} {ms:7.1f} {statistics.median(cpu):8.1f} {max(gaps):12.1f} "
                      f"{max(memory):9.0f} {calls[0]:7.0f} {calls[0]*1000/ms:9.0f} "
                      f"{max(blocks):14.0f} {min(priority):6.0f}", flush=True)


if __name__ == "__main__":
    main()
