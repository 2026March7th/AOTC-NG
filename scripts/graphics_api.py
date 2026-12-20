"""Generate an Android graphics symbol allowlist from the build NDK."""
from pathlib import Path
import re
import sys

headers = Path(sys.argv[1])
entries = {}
# The 64-bit Android and host ABIs assign floats to separate registers.
# Count integer/pointer arguments so a short call never reads the guest stack.
for name, lib in (("GLES/gl.h", "ES1"), ("GLES3/gl32.h", "ES3"), ("EGL/egl.h", "EGL")):
    text = (headers / name).read_text()
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    for match in re.finditer(r"\b(?:EGL|GL)_?APIENTRY\s+((?:egl|gl)\w+)\s*\(([^()]*)\)\s*;", text):
        symbol, params = match.groups()
        if symbol == "eglGetProcAddress" or "Callback" in symbol:
            continue
        types = [p.strip() for p in params.split(",") if p.strip() not in ("", "void")]
        count = sum("*" in p or not re.match(r"(?:GLfloat|GLclampf|GLdouble)\b", p) for p in types)
        if count <= 12:
            entries[symbol] = (lib, count)

# Additional pointer/integer-only extensions. Never pass guest callback
# addresses or return host code pointers to the guest.
for symbol in (
    "eglCreateImageKHR", "eglDestroyImageKHR", "eglCreateSyncKHR", "eglDestroySyncKHR",
    "eglWaitSyncKHR", "eglClientWaitSyncKHR", "eglGetSyncAttribKHR", "eglPresentationTimeANDROID",
    "eglDupNativeFenceFDANDROID", "eglGetNativeClientBufferANDROID", "eglSetDamageRegionKHR",
    "eglSwapBuffersWithDamageKHR", "eglSwapBuffersWithDamageEXT", "glEGLImageTargetTexture2DOES",
    "glEGLImageTargetRenderbufferStorageOES", "glGenVertexArraysOES", "glBindVertexArrayOES",
    "glDeleteVertexArraysOES", "glDiscardFramebufferEXT", "glMapBufferOES", "glUnmapBufferOES",
):
    entries[symbol] = ("EXT", 8)

for required in ("eglInitialize", "eglCreateWindowSurface", "glClearColor", "glDrawArrays", "glMatrixMode"):
    if required not in entries:
        raise ValueError(f"missing function in NDK headers: {required}")
if entries.get("glTexImage2D") != ("ES3", 9):
    raise ValueError("unexpected glTexImage2D prototype")
for symbol, (library, count) in sorted(entries.items()):
    print(f'    {{"{symbol}", {library}, {count}}},')
