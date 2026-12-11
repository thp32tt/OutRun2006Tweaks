#!/usr/bin/env python3
"""Synthetic positive/negative Ferrari exact-body conversion and rights gate."""
import copy
import hashlib
import json
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "ferrari16"))
from exact_variant_quality_gate import EXACT, audit_manifest, validate_one, GateError  # noqa: E402
from ferrari16_overlay_status_test import valid_v4  # noqa: E402
import zlib


def glb(path: Path, *, triangles: int = 1, width: int = 2,
        defect: str = "", indexed: bool = True) -> None:
    png = b"\x89PNG\r\n\x1a\n" + struct.pack(">I", 13) + b"IHDR"
    png += struct.pack(">II", width, width) + b"\x08\x06\x00\x00\x00"
    png += b"\x00\x00\x00\x00"
    raw = bytearray()
    views = []

    def append(data: bytes) -> int:
        raw.extend(b"\x00" * ((-len(raw)) % 4))
        views.append({"buffer": 0, "byteOffset": len(raw), "byteLength": len(data)})
        raw.extend(data)
        return len(views) - 1

    count = triangles * 3
    positions = [0.,0.,0., 1.,0.,0., 0.,1.,0.] * triangles
    normals = [0.,0.,1.] * count
    uvs = [0.,0., 1.,0., 0.,1.] * triangles
    if defect == "nan-position":
        positions[-1] = float("nan")
    elif defect == "inf-normal":
        normals[-1] = float("inf")
    elif defect == "zero-normal":
        normals[-3:] = [0.,0.,0.]
    elif defect == "nan-uv":
        uvs[-1] = float("nan")
    if defect in ("strided-position", "strided-nan-position"):
        if defect == "strided-nan-position":
            positions[-1] = float("nan")
        position = append(b"".join(struct.pack("<3fI", *positions[i:i+3], 0x7fc00000)
                                   for i in range(0, len(positions), 3)))
        views[position]["byteStride"] = 16
    else:
        position = append(struct.pack("<" + "f" * len(positions), *positions))
    normal = append(struct.pack("<" + "f" * len(normals), *normals))
    uv = append(struct.pack("<" + "f" * len(uvs), *uvs))
    indices = list(range(count))
    if defect == "index-oob":
        indices[-1] = count
    index = append(struct.pack("<" + "H" * count, *indices))
    image0, image1 = append(png), append(png)
    accessors = [
        {"bufferView": position, "componentType": 5126, "type": "VEC3", "count": count},
        {"bufferView": normal, "componentType": 5126, "type": "VEC3", "count": count},
        {"bufferView": uv, "componentType": 5126, "type": "VEC2", "count": count},
        {"bufferView": index, "componentType": 5123, "type": "SCALAR", "count": count},
    ]
    primitive = {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "mode": 4}
    primitive["material"] = 0
    if indexed:
        primitive["indices"] = 3
    if defect == "attribute-reference":
        primitive["attributes"]["NORMAL"] = 99
    elif defect == "missing-view":
        del accessors[0]["bufferView"]
    elif defect == "short-view":
        views[position]["byteLength"] -= 4
    elif defect == "count-mismatch":
        accessors[1]["count"] -= 1
    elif defect == "foreign-buffer":
        views[uv]["buffer"] = 1
    elif defect == "image-buffer":
        views[image0]["buffer"] = 1
    elif defect == "index-format":
        accessors[3]["componentType"] = 5122
    elif defect == "sparse":
        accessors[0]["sparse"] = {"count": 1}
    doc = {
        "asset": {"version": "2.0"},
        "buffers": [{"byteLength": len(raw)}],
        "bufferViews": views,
        "images": [{"name": "normal", "bufferView": image0, "mimeType": "image/png"},
                   {"name": "orm", "bufferView": image1, "mimeType": "image/png"}],
        "textures": [{"source": 0}, {"source": 1}],
        "materials": [{
            "normalTexture": {"index": 0},
            "pbrMetallicRoughness": {"metallicRoughnessTexture": {"index": 1}},
        }],
        "accessors": accessors,
        "meshes": [{"primitives": [primitive]}],
        "nodes": [{"mesh": 0}],
        "scenes": [{"nodes": [0]}],
        "scene": 0,
    }
    if defect == "scene-nested":
        doc["nodes"] = [{"children": [1]}, {"mesh": 0}]
    elif defect == "scene-single-implicit":
        del doc["scene"]
    elif defect == "scene-unreferenced":
        doc["nodes"] = [{}]
    elif defect == "scene-other-only":
        doc["nodes"] = [{"mesh": 0}, {}]
        doc["scenes"] = [{"nodes": [0]}, {"nodes": [1]}]
        doc["scene"] = 1
    elif defect == "scene-duplicate-instance":
        doc["nodes"].append({"mesh": 0})
        doc["scenes"][0]["nodes"].append(1)
    elif defect == "scene-skinned":
        doc["skins"] = [{"joints": [1]}]
        doc["nodes"].append({"translation": [0., 2., 0.]})
        doc["scenes"][0]["nodes"].append(1)
        doc["nodes"][0]["skin"] = 0
        for role, data, ty in (
                ("JOINTS_0", bytes(4*count), 5121),
                ("WEIGHTS_0", struct.pack("<" + str(4*count) + "f", *([1., 0., 0., 0.]*count)), 5126)):
            accessors.append({"bufferView": append(data), "componentType": ty,
                              "type": "VEC4", "count": count})
            primitive["attributes"][role] = len(accessors) - 1
        doc["buffers"][0]["byteLength"] = len(raw)
    elif defect in ("mesh-morph", "node-morph", "animated-morph", "zero-morph", "override-zero-morph"):
        delta = append(struct.pack("<9f", *([0., 2., 0.] * 3)))
        accessors.append({"bufferView": delta, "componentType": 5126,
                          "type": "VEC3", "count": count})
        primitive["targets"] = [{"POSITION": len(accessors) - 1}]
        if defect == "animated-morph":
            times = append(struct.pack("<2f", 0., 1.))
            weights = append(struct.pack("<2f", 0., 1.))
            accessors.extend({"bufferView": v, "componentType": 5126, "type": "SCALAR",
                              "count": 2} for v in (times, weights))
            doc["animations"] = [{"samplers": [{"input": len(accessors)-2,
                                                 "output": len(accessors)-1}],
                                   "channels": [{"sampler": 0,
                                                 "target": {"node": 0, "path": "weights"}}]}]
        elif defect == "mesh-morph":
            doc["meshes"][0]["weights"] = [1.]
        elif defect == "override-zero-morph":
            doc["meshes"][0]["weights"] = [1.]
            doc["nodes"][0]["weights"] = [0.]
        elif defect == "node-morph":
            doc["nodes"][0]["weights"] = [1.]
        doc["buffers"][0]["byteLength"] = len(raw)
    elif defect == "scene-cycle":
        doc["nodes"][0]["children"] = [0]
    elif defect == "scene-bad-node":
        doc["scenes"][0]["nodes"] = [99]
    elif defect == "scene-bad-mesh":
        doc["nodes"][0]["mesh"] = 99
    elif defect == "scene-ambiguous":
        doc["scenes"].append({"nodes": [0]})
        del doc["scene"]
    elif defect == "scene-missing":
        del doc["scenes"]
    elif defect == "scene-gpu-instance":
        doc["nodes"][0]["extensions"] = {"EXT_mesh_gpu_instancing": {"attributes": {"TRANSLATION": 0}}}
    material = doc["materials"][0]
    if defect == "missing-material":
        del primitive["material"]
    elif defect == "orphan-normal":
        del material["normalTexture"]
    elif defect == "orphan-orm":
        del material["pbrMetallicRoughness"]["metallicRoughnessTexture"]
    elif defect == "bad-texture":
        material["normalTexture"]["index"] = 99
    elif defect == "bad-image":
        doc["textures"][0]["source"] = 99
    elif defect == "wrong-uv":
        material["normalTexture"]["texCoord"] = 1
    elif defect == "uv-transform":
        material["normalTexture"]["extensions"] = {"KHR_texture_transform": {"offset": [1, 0]}}
    elif defect == "swap-roles":
        material["normalTexture"]["index"] = 1
        material["pbrMetallicRoughness"]["metallicRoughnessTexture"]["index"] = 0
    elif defect == "alpha-change":
        material["alphaMode"] = "BLEND"
    elif defect == "alpha-mask":
        material["alphaMode"] = "MASK"
    elif defect == "mixed-alpha":
        glass = copy.deepcopy(material)
        glass["alphaMode"] = "BLEND"
        doc["materials"].append(glass)
        second = copy.deepcopy(primitive)
        second["material"] = 1
        doc["meshes"][0]["primitives"].append(second)
    elif defect == "default-factors":
        material["pbrMetallicRoughness"].update(
            baseColorFactor=[1., 1., 1., 1.], metallicFactor=1., roughnessFactor=1.)
        material["normalTexture"]["scale"] = 1.
        material["emissiveFactor"] = [0., 0., 0.]
        material["doubleSided"] = False
        doc["samplers"] = [{"wrapS": 10497, "wrapT": 10497}]
        doc["textures"][0]["sampler"] = 0
    elif defect == "normal-scale":
        material["normalTexture"]["scale"] = 0.
    elif defect == "metallic-factor":
        material["pbrMetallicRoughness"]["metallicFactor"] = 0.25
    elif defect == "roughness-factor":
        material["pbrMetallicRoughness"]["roughnessFactor"] = 0.5
    elif defect == "alpha-factor":
        material["pbrMetallicRoughness"]["baseColorFactor"] = [1, 1, 1, .2]
    elif defect == "emissive-factor":
        material["emissiveFactor"] = [.5, 0, 0]
    elif defect == "double-sided":
        material["doubleSided"] = True
    elif defect == "invalid-factor":
        material["pbrMetallicRoughness"]["metallicFactor"] = True
    elif defect == "nonfinite-factor":
        material["normalTexture"]["scale"] = float("nan")
    elif defect == "clamp-sampler":
        doc["samplers"] = [{"wrapS": 33071}]
        doc["textures"][0]["sampler"] = 0
    elif defect == "nearest-sampler":
        doc["samplers"] = [{"magFilter": 9728}]
        doc["textures"][0]["sampler"] = 0
    elif defect == "invalid-sampler":
        doc["textures"][0]["sampler"] = 99
    elif defect == "invalid-filter":
        doc["samplers"] = [{"minFilter": 1234}]
        doc["textures"][0]["sampler"] = 0
    elif defect == "reorder-textures":
        doc["textures"].reverse()
        material["normalTexture"]["index"] = 1
        material["pbrMetallicRoughness"]["metallicRoughnessTexture"]["index"] = 0
    j = json.dumps(doc, separators=(",", ":")).encode()
    j += b" " * ((-len(j)) % 4)
    raw += b"\x00" * ((-len(raw)) % 4)
    data = b"glTF" + struct.pack("<2I", 2, 12 + 8 + len(j) + 8 + len(raw))
    data += struct.pack("<2I", len(j), 0x4e4f534a) + j
    data += struct.pack("<2I", len(raw), 0x004e4942) + raw
    path.write_bytes(data)


def mapped_v4() -> bytes:
    initial = valid_v4()
    payload = initial[36:]
    pos = payload.index(b"OVCPBR3!") + 8 + 12
    dds_start = payload.index(b"DDS ") - 4
    dds_size = struct.unpack_from("<I", payload, dds_start)[0]
    dds = payload[dds_start + 4:dds_start + 4 + dds_size]
    mapped = payload[:pos] + (struct.pack("<I", len(dds)) + dds) * 2
    mapped += payload[pos + 8:]  # skip the original two empty map lengths
    header = b"OVRCABH4" + struct.pack("<7I", 4, 1, 1, 3, 1,
                                         len(mapped), zlib.crc32(mapped) & 0xffffffff)
    return header + mapped


def two_group_v4(second_name: bytes) -> bytes:
    initial = mapped_v4()
    payload = initial[36:]
    name_size, _, vertices, indices, index_width = struct.unpack_from(
        "<HHIII", payload)
    end = 16 + name_size + vertices * 32 + indices * index_width
    # Same material and geometry; only the second mesh name changes
    # the runtime's opaque/blended render route.
    second = struct.pack("<HHIII", len(second_name), 0, vertices, indices,
                         index_width) + second_name + payload[16 + name_size:end]
    payload = payload[:end] + second + payload[end:]
    return b"OVRCABH4" + struct.pack("<7I", 4, 2, 1, 6, 2,
                                    len(payload), zlib.crc32(payload) & 0xffffffff) + payload


def hashed(path: Path) -> dict:
    return {"path": path.name, "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


def expected_fail(entry: dict, root: Path, fragment: str) -> None:
    try:
        validate_one(entry, root)
    except GateError as exc:
        assert fragment in str(exc), (fragment, str(exc))
    else:
        raise AssertionError("negative fixture incorrectly passed: " + fragment)


def main() -> None:
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        source, converted = root / "source.glb", root / "converted.glb"
        glb(source)
        glb(converted)
        ovc = root / "converted.ovc"
        ovc.write_bytes(mapped_v4())
        record = root / "rights.txt"
        record.write_text("Synthetic PRIVATE TEST rights acknowledgement only.")
        shot0, shot1 = root / "source.png", root / "converted.png"
        shot0.write_bytes(b"fixture source image")
        shot1.write_bytes(b"fixture converted image")
        entry = {
            "car_id": 8, "variant": "328 GTS", "roof": "removable-targa",
            "vehicle_reference_url": "https://example.org/328-gts-reference",
            "asset_provenance_url": "https://example.org/creator-license",
            "authorized_use": "PRIVATE_MODDING_DOCUMENTED",
            "redistribution_allowed": False,
            "manual_review": {k: True for k in (
                "body_variant", "interior", "four_wheels", "materials_uv",
                "normal_orm", "side_by_side_preview")},
            "rights_record": hashed(record), "source_preview": hashed(shot0),
            "converted_preview": hashed(shot1),
            "source_glb": hashed(source), "converted_glb": hashed(converted),
            "ovc4": hashed(ovc),
        }
        assert validate_one(entry, root)["status"] == "PASS_STATIC_SOURCE_ONLY"
        # Exercise both supported primitive routes and reject metadata-only
        # meshes even when provenance hashes and reported triangle counts match.
        glb(converted, indexed=False)
        nonindexed = copy.deepcopy(entry)
        nonindexed["converted_glb"] = hashed(converted)
        assert validate_one(nonindexed, root)["status"] == "PASS_STATIC_SOURCE_ONLY"
        for defect, reason in (
            ("attribute-reference", "accessor reference"),
            ("missing-view", "bufferView reference"),
            ("short-view", "accessor byte bounds"),
            ("count-mismatch", "vertex attribute count mismatch"),
            ("foreign-buffer", "bufferView bounds"),
            ("image-buffer", "bufferView bounds"),
            ("index-format", "index format"),
            ("index-oob", "index out of bounds"),
            ("sparse", "unsupported accessor"),
            ("nan-position", "nonfinite vertex attribute: POSITION"),
            ("inf-normal", "nonfinite vertex attribute: NORMAL"),
            ("zero-normal", "zero-length normal"),
            ("nan-uv", "nonfinite vertex attribute: TEXCOORD_0"),
            ("strided-nan-position", "nonfinite vertex attribute: POSITION"),
        ):
            glb(converted, defect=defect)
            wrong = copy.deepcopy(entry)
            wrong["converted_glb"] = hashed(converted)
            expected_fail(wrong, root, reason)
        # Identical image inventory and triangle count are insufficient.
        # Exercise all four exact slots; index reordering is benign but
        # semantic role loss/swaps and unsupported UV routes are not.
        for cid, (variant, roof) in EXACT.items():
            candidate = copy.deepcopy(entry)
            candidate.update(car_id=cid, variant=variant, roof=roof)
            if cid == 6:
                candidate["one_off_chassis"] = "62897"
            glb(converted, defect="reorder-textures")
            candidate["converted_glb"] = hashed(converted)
            assert validate_one(candidate, root)["status"] == "PASS_STATIC_SOURCE_ONLY"
            glb(converted, defect="default-factors")
            candidate["converted_glb"] = hashed(converted)
            assert validate_one(candidate, root)["status"] == "PASS_STATIC_SOURCE_ONLY"
            # Definition inventory cannot stand in for the selected scene.
            for defect in ("scene-nested", "scene-single-implicit", "zero-morph", "override-zero-morph"):
                glb(converted, defect=defect)
                candidate["converted_glb"] = hashed(converted)
                assert validate_one(candidate, root)["status"] == "PASS_STATIC_SOURCE_ONLY"
            for defect, reason in (
                ("scene-unreferenced", "unreferenced mesh"),
                ("scene-other-only", "unreferenced mesh"),
                ("scene-duplicate-instance", "instancing requires flattening"),
                ("scene-cycle", "cycle or shared node"),
                ("scene-bad-node", "scene node reference"),
                ("scene-bad-mesh", "scene mesh reference"),
                ("scene-ambiguous", "default scene ambiguous"),
                ("scene-missing", "scene mesh provenance missing"),
                ("scene-gpu-instance", "GPU mesh instancing requires flattening"),
                ("scene-skinned", "skin requires baking"),
                ("mesh-morph", "morph targets require baking"),
                ("node-morph", "morph targets require baking"),
                ("animated-morph", "morph targets require baking"),
            ):
                for target, key in ((source, "source_glb"), (converted, "converted_glb")):
                    glb(source)
                    glb(converted)
                    glb(target, defect=defect)
                    candidate["source_glb"] = hashed(source)
                    candidate["converted_glb"] = hashed(converted)
                    expected_fail(candidate, root, reason)
            glb(source)
            candidate["source_glb"] = hashed(source)
            # Preserve identical non-default settings, but reject silent
            # edits with unchanged texture names, dimensions and geometry.
            for defect in ("normal-scale", "metallic-factor", "roughness-factor",
                           "alpha-factor", "emissive-factor", "double-sided",
                           "clamp-sampler", "nearest-sampler"):
                glb(converted, defect=defect)
                candidate["converted_glb"] = hashed(converted)
                expected_fail(candidate, root, "material texture binding/triangle mismatch")
                glb(source, defect=defect)
                candidate["source_glb"] = hashed(source)
                assert validate_one(candidate, root)["status"] == "PASS_STATIC_SOURCE_ONLY"
                glb(source)
                candidate["source_glb"] = hashed(source)
            for defect, reason in (
                ("invalid-factor", "invalid material factor"),
                ("nonfinite-factor", "invalid material factor"),
                ("invalid-sampler", "sampler reference"),
                ("invalid-filter", "sampler filter"),
            ):
                glb(converted, defect=defect)
                candidate["converted_glb"] = hashed(converted)
                expected_fail(candidate, root, reason)
            glb(converted, defect="strided-position")
            candidate["converted_glb"] = hashed(converted)
            assert validate_one(candidate, root)["status"] == "PASS_STATIC_SOURCE_ONLY"
            # Both source and converted evidence must contain usable values.
            for defect, reason in (("nan-position", "nonfinite vertex attribute"),
                                   ("zero-normal", "zero-length normal"),
                                   ("nan-uv", "nonfinite vertex attribute")):
                glb(source, defect=defect)
                candidate["source_glb"] = hashed(source)
                expected_fail(candidate, root, reason)
            glb(source)
            candidate["source_glb"] = hashed(source)
            for defect, reason in (
                ("missing-material", "primitive material reference"),
                ("orphan-normal", "missing normal binding"),
                ("orphan-orm", "missing metallic_roughness binding"),
                ("bad-texture", "texture reference"),
                ("bad-image", "texture image reference"),
                ("wrong-uv", "unsupported texture UV mapping"),
                ("uv-transform", "unsupported texture UV mapping"),
                ("swap-roles", "material texture binding/triangle mismatch"),
                ("alpha-change", "material texture binding/triangle mismatch"),
            ):
                glb(converted, defect=defect)
                candidate["converted_glb"] = hashed(converted)
                expected_fail(candidate, root, reason)
        # All four exact slots: equal total triangles, valid CRC and
        # complete opaque PBR still must not hide a wrong alpha draw pass.
        for cid, (variant, roof) in EXACT.items():
            candidate = copy.deepcopy(entry)
            candidate.update(car_id=cid, variant=variant, roof=roof)
            if cid == 6:
                candidate["one_off_chassis"] = "62897"
            for name in (b"EXT_GLASS_00", b"F50_GLASS_00"):
                glb(source, defect="mixed-alpha")
                glb(converted, defect="mixed-alpha")
                ovc.write_bytes(two_group_v4(name))
                for key, path in (("source_glb", source), ("converted_glb", converted), ("ovc4", ovc)):
                    candidate[key] = hashed(path)
                row = validate_one(candidate, root)
                assert (row["opaque_triangles"], row["glass_triangles"]) == (1, 1)
                ovc.write_bytes(two_group_v4(b"EXT_OPAQUE_01"))
                candidate["ovc4"] = hashed(ovc)
                expected_fail(candidate, root, "alpha draw-pass triangle mismatch")
                # Inverse: opaque source promoted into transparent pass.
                glb(source, triangles=2)
                glb(converted, triangles=2)
                ovc.write_bytes(two_group_v4(name))
                for key, path in (("source_glb", source), ("converted_glb", converted), ("ovc4", ovc)):
                    candidate[key] = hashed(path)
                expected_fail(candidate, root, "alpha draw-pass triangle mismatch")
                ovc.write_bytes(two_group_v4(b"EXT_OPAQUE_01"))
                candidate["ovc4"] = hashed(ovc)
                row = validate_one(candidate, root)
                assert (row["opaque_triangles"], row["glass_triangles"]) == (2, 0)
            # MASK is not silently treated as OPAQUE by the approval gate.
            for target in (source, converted):
                glb(source)
                glb(converted)
                glb(target, defect="alpha-mask")
                ovc.write_bytes(mapped_v4())
                for key, path in (("source_glb", source), ("converted_glb", converted), ("ovc4", ovc)):
                    candidate[key] = hashed(path)
                expected_fail(candidate, root, "alpha MASK unsupported")
        glb(source)
        glb(converted)
        ovc.write_bytes(mapped_v4())
        wrong = copy.deepcopy(entry)
        wrong["variant"] = "328 GTB"
        expected_fail(wrong, root, "wrong exact body")
        wrong = copy.deepcopy(entry)
        wrong["redistribution_allowed"] = True
        expected_fail(wrong, root, "public asset shipping")
        wrong = copy.deepcopy(entry)
        wrong["manual_review"]["four_wheels"] = False
        expected_fail(wrong, root, "review missing")
        wrong = copy.deepcopy(entry)
        wrong["rights_record"]["sha256"] = "0" * 64
        expected_fail(wrong, root, "SHA256 mismatch")
        glb(converted, width=1)
        wrong = copy.deepcopy(entry)
        wrong["converted_glb"] = hashed(converted)
        expected_fail(wrong, root, "silent texture downscale")
        glb(converted, triangles=2)
        wrong["converted_glb"] = hashed(converted)
        expected_fail(wrong, root, "triangle loss/decimation")
        glb(converted)
        wrong = copy.deepcopy(entry)
        wrong["roof"] = "coupe"
        expected_fail(wrong, root, "wrong exact body")
        wrong = copy.deepcopy(entry)
        wrong["car_id"] = 6
        wrong["variant"] = "Testarossa Spider"
        wrong["roof"] = "open-top-one-off-1986"
        expected_fail(wrong, root, "one-off chassis")
        wrong["one_off_chassis"] = "62897"
        assert validate_one(wrong, root)["status"] == "PASS_STATIC_SOURCE_ONLY"
        manifest = root / "manifest.json"
        manifest.write_text(json.dumps({"schema_version": 1, "cars": [entry]}))
        rows = audit_manifest(manifest)
        assert len(rows) == 4 and [x["status"] for x in rows].count("BLOCKED") == 3
        assert len(EXACT) == 4
    print("FERRARI16_EXACT_VARIANT_PROVENANCE_CONVERSION_POSITIVE_NEGATIVE_PASS")


if __name__ == "__main__":
    main()
