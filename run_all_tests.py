#!/usr/bin/env python3
import os
import sys
import subprocess

ROOT = os.path.dirname(os.path.abspath(__file__))

def main():
    print("=== Running all production-ready tests via pytest ===")
    result = subprocess.run([sys.executable, "-m", "pytest", "tests/unit", "tests/functional", "tests/performance", "tests/simulation", "-v"], cwd=ROOT, capture_output=False)
    sys.exit(result.returncode)

if __name__ == "__main__":
    main()
