"""Writes artwork as compressed C++ arrays, read by src/fern/Packed.cpp."""
import zlib

def array(name, data, per=24):
    rows = [", ".join(f"0x{b:02x}" for b in data[i:i + per]) for i in range(0, len(data), per)]
    return f"inline constexpr uint8_t {name}[] = {{\n  " + ",\n  ".join(rows) + "};\n"

def packed_array(name, data):
    squeeze = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    small = squeeze.compress(bytes(data)) + squeeze.flush()
    return array(name + "_DATA", small) + f"inline constexpr Packed {name} = {{{name}_DATA, {len(small)}, {len(data)}}};\n", len(small)
