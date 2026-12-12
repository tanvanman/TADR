#!/usr/bin/env python3
"""tadr-cli: launch and drive TADR games through TADR's debug pipe. `tadr-cli --help`; SKILL.md is the manual."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tadrdrive.cli import main  # noqa: E402

sys.exit(main())
