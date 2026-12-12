"""Assert that source identity is reported by the real stock fallback and staged paths."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
hook = (root / "src/hooks_graphics.cpp").read_text(encoding="utf-8")
warmup = hook.split('if(const char* reason=OutRunVRStereo::NativeVehicleReplacementBlockReason())', 1)[1]
warmup = warmup.split('auto ticket=PrepareF50External(player);', 1)[0]
failure = warmup.split('fallback("BODY_SIDECAR_FAILED",', 1)
assert len(failure) == 2 and 'body.SourceName()' in failure[1].split(';', 1)[0]
stats = hook.split('VR EXTERNAL ATOMIC NATIVE F50:', 1)[1].split('original=RETAINED', 1)
assert 'source={}' in stats[0] and 'GlobalGpu().SourceName()' in stats[1].split('timing&&', 1)[0]
print("AC_KN5_SOURCE_DIAGNOSTIC_ROUTE_PASS")
