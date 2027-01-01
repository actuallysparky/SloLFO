#!/usr/bin/env python3
"""Check the RP2350 application against its partition after the resident loader."""
from pathlib import Path
import sys
binary = Path(sys.argv[1])
limit = 0x1f0000
size = binary.stat().st_size
print(f'Application image {size} bytes, partition limit {limit} bytes')
if size > limit:
    raise SystemExit('Application exceeds its flash partition')
