"""Three-page deterministic fixture for the pinned PDF reader."""
from pathlib import Path
import sys


def fixture():
    """Three full-page, independently identifiable test pages. No external resources."""
    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Count 3 /Kids [4 0 R 6 0 R 8 0 R] >>",
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    ]
    for i, color in enumerate(("0.8 0.1 0.2", "0.1 0.65 0.3", "0.1 0.3 0.85"), 1):
        stream = (f"{color} rg 0 0 360 550 re f\n"
                  f"1 1 1 rg BT /F1 23 Tf 34 430 Td (AOTC-NG / PAGE {i}) Tj ET\n"
                  f"BT /F1 80 Tf 155 230 Td ({i}) Tj ET\n"
                  f"1 1 1 rg 35 65 {70 * i} 18 re f\n").encode("ascii")
        objects.append((f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 360 550] "
                        f"/Resources << /Font << /F1 3 0 R >> >> /Contents {3 + 2*i} 0 R >>").encode("ascii"))
        objects.append(f"<< /Length {len(stream)} >>\nstream\n".encode("ascii") + stream + b"endstream")
    pdf = bytearray(b"%PDF-1.4\n")
    offsets = []
    for n, data in enumerate(objects, 1):
        offsets.append(len(pdf))
        pdf.extend(f"{n} 0 obj\n".encode("ascii") + data + b"\nendobj\n")
    start = len(pdf)
    pdf.extend(f"xref\n0 {len(objects)+1}\n0000000000 65535 f \n".encode("ascii"))
    for offset in offsets:
        pdf.extend(f"{offset:010} 00000 n \n".encode("ascii"))
    pdf.extend((f"trailer\n<< /Size {len(objects)+1} /Root 1 0 R >>\n"
                f"startxref\n{start}\n%%EOF\n").encode("ascii"))
    return bytes(pdf)


if __name__ == "__main__":
    Path(sys.argv[1]).write_bytes(fixture())
