"""Rebuild the five procedural meshes in Assets/Meshes using the UrsaMesh v1 layout."""
import argparse
import json
import math
from pathlib import Path
import struct

DESTINATION = Path(__file__).resolve().parents[1] / "Assets" / "Meshes"
SEGMENTS = 24


def packed(values, code="f"):
    scalars = list(values)
    return {"$ursaBytes": list(struct.pack(f"<{len(scalars)}{code}", *scalars))}


def circle(i):
    angle = math.tau * i / SEGMENTS
    return round(math.cos(angle), 12), round(math.sin(angle), 12)


class Mesh:
    def __init__(self):
        self.vertices = []
        self.indices = []

    def vertex(self, position, normal, uv, tangent):
        self.vertices.append((position, normal, uv, tangent))
        return len(self.vertices) - 1

    def surface(self, rings):
        # Each ring gives radius, height, radial and vertical normal, and V.
        # Duplicate the UV seam and emit only one triangle per segment at poles.
        previous = None
        for radius, height, radial, vertical, v in rings:
            start = len(self.vertices)
            for i in range(SEGMENTS + 1):
                x, z = circle(i)
                self.vertex((radius * x, height, radius * z), (radial * x, vertical, radial * z),
                            (i / SEGMENTS, v), (-z, 0, x, -1))
            if previous is not None:
                for i in range(SEGMENTS):
                    a, b = previous + i, start + i
                    if previous_radius:
                        self.indices.extend((a, a + 1, b))
                    if radius:
                        self.indices.extend((b, a + 1, b + 1))
            previous, previous_radius = start, radius

    def cap(self, y):
        normal, tangent = (0, y, 0), (1, 0, 0, -y)
        center = self.vertex((0, y, 0), normal, (0.5, 0.5), tangent)
        for i in range(SEGMENTS):
            x, z = circle(i)
            self.vertex((x / 2, y, z / 2), normal, ((x + 1) / 2, (z + 1) / 2), tangent)
        for i in range(SEGMENTS):
            a, b = center + 1 + i, center + 1 + (i + 1) % SEGMENTS
            self.indices.extend((center, a, b) if y > 0 else (center, b, a))

    def archive(self, guid):
        def stream(column):
            return packed(value for vertex in self.vertices for value in vertex[column])

        axes = list(zip(*(vertex[0] for vertex in self.vertices)))
        count = len(self.vertices)
        data = {
            "dataVersion": 1, "vertexCount": count,
            "positions": stream(0), "normals": stream(1), "uv0": stream(2),
            "colors": packed([1] * (4 * count)), "tangents": stream(3),
            "indices": packed(self.indices, "I"), "indexCount": len(self.indices),
            "subMeshes": [{"firstIndex": 0, "indexCount": len(self.indices), "baseVertex": 0}],
            "bounds": {"empty": False, "minimum": packed(map(min, axes)), "maximum": packed(map(max, axes))},
            "skeleton": None, "skinInfluences": packed([]),
        }
        return {"format": "UrsaMesh", "version": 1, "id": guid, "localFileId": 0, "data": data}


def rounded(capsule):
    rings = []
    for i in range(-6, 7):
        radial, vertical = circle(i)
        # The capsule has two equators, one at each end of the straight section.
        offsets = (-0.5, 0.5) if i == 0 else (math.copysign(0.5, i),)
        for offset in offsets if capsule else (0,):
            height = vertical / 2 + offset
            rings.append((radial / 2, height, radial, vertical, (height + 1) / 2 if capsule else (i + 6) / 12))
    mesh = Mesh()
    mesh.surface(rings)
    return mesh


def cylinder():
    mesh = Mesh()
    mesh.surface([(0.5, -1, 1, 0, 0), (0.5, 1, 1, 0, 1)])
    for y in (-1, 1):
        mesh.cap(y)
    return mesh


def flat(horizontal):
    mesh = Mesh()
    for u, v in ((0, 0), (1, 0), (1, 1), (0, 1)):
        x, y = u - 0.5, v - 0.5
        position = (10 * x, 0, 10 * y) if horizontal else (x, y, 0)
        normal = (0, 1, 0) if horizontal else (0, 0, -1)
        mesh.vertex(position, normal, (u, v), (1, 0, 0, -1))
    mesh.indices = [0, 1, 2, 0, 2, 3]
    return mesh


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify the checked-in meshes without writing")
    args = parser.parse_args()
    shapes = {
        "Sphere": ("00a0adcc-a182-4984-903c-92c73f5b6b40", rounded(False)),
        "Capsule": ("dc5f9be6-9ca9-4c49-8873-b5a3f163e722", rounded(True)),
        "Cylinder": ("e3516d39-c162-4407-b7ec-0d66fda138ff", cylinder()),
        "Plane": ("e3627b08-ca61-4095-98a8-fbfb8bc945e6", flat(True)),
        "Quad": ("654ee803-d1f6-432a-ae27-79d6bbb7dca1", flat(False)),
    }
    owners = {guid: DESTINATION / (name + ".ursamesh.meta") for name, (guid, _) in shapes.items()}
    if len(owners) != len(shapes):
        raise SystemExit("Duplicate primitive GUID")
    for path in DESTINATION.parent.rglob("*.meta"):
        guid = json.loads(path.read_text(encoding="utf-8-sig")).get("guid")
        if guid in owners and path != owners[guid]:
            raise SystemExit(f"Primitive GUID already in use: {path}")
    for name, (guid, mesh) in shapes.items():
        metadata = {"folder": False, "guid": guid, "importer": "", "importerVersion": 0, "settings": {}, "version": 1}
        for ext, content in [(".ursamesh", mesh.archive(guid)), (".ursamesh.meta", metadata)]:
            path = DESTINATION / (name + ext)
            if args.check:
                if json.loads(path.read_text(encoding="utf-8")) != content:
                    raise SystemExit(f"Out of date: {path}")
            else:
                options = {"indent": 2} if ext.endswith(".meta") else {"separators": (",", ":")}
                path.write_text(json.dumps(content, **options) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
