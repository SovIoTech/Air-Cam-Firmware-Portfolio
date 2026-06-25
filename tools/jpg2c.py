import sys
import os

def convert_image(image_path, output_path):
    with open(image_path, "rb") as f:
        data = f.read()

    with open(output_path, "w") as f:
        f.write(f"// Generated from {os.path.basename(image_path)}\n")
        f.write(f"// Size: {len(data)} bytes\n\n")
        f.write("#include <stdint.h>\n\n")
        f.write(f"static const size_t test_image_len = {len(data)};\n")
        f.write("static const uint8_t test_image_data[] = {\n")

        for i, byte in enumerate(data):
            if i % 12 == 0:
                f.write("    ")
            f.write(f"0x{byte:02X}, ")
            if i % 12 == 11:
                f.write("\n")

        f.write("\n};\n")

    print(f"Success! Created {output_path} ({len(data)} bytes)")

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python jpg2c.py <image_file>")
    else:
        convert_image(sys.argv[1], "main/test_image.h")
