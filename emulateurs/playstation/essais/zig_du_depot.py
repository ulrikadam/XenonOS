"""The compiler of the XenonOS repository, found as scripts/build.py finds it (tools/zig, or $ZIG)."""
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]          # emulateurs/playstation/essais -> the repository
sys.path.insert(0, str(REPO / "scripts"))
from build import find_zig  # noqa: E402

ZIG = str(find_zig())
