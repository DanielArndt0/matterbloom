from io import BytesIO
from pathlib import Path
import struct

import zlib


class Image:
    class Resampling:
        NEAREST = 0

    def __init__(self, size):
        self.width, self.height = size
        self.pixels = [[(0, 0, 0, 0)] * self.width for _ in range(self.height)]

    @staticmethod
    def new(mode, size):
        return Image(size)

    def resize(self, size, resampling):
        result = Image(size)
        for y in range(result.height):
            for x in range(result.width):
                result.pixels[y][x] = self.pixels[y * self.height // result.height][x * self.width // result.width]
        return result

    def save(self, destination, format="PNG"):
        def chunk(name, value):
            return struct.pack(">I", len(value)) + name + value + struct.pack(">I", zlib.crc32(name + value))
        raw = b"".join(b"\x00" + bytes(channel for pixel in row for channel in pixel) for row in self.pixels)
        data = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", self.width, self.height, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
        if hasattr(destination, "write"):
            destination.write(data)
        else:
            Path(destination).write_bytes(data)


class ImageDraw:
    class Draw:
        def __init__(self, image):
            self.image = image

        def point(self, point, fill):
            x, y = point
            if 0 <= x < self.image.width and 0 <= y < self.image.height:
                self.image.pixels[y][x] = tuple(bytes.fromhex(fill[1:])) + (255,)

        def rectangle(self, bounds, fill):
            x0, y0, x1, y1 = bounds
            for y in range(y0, y1 + 1):
                for x in range(x0, x1 + 1):
                    self.point((x, y), fill)

        def line(self, points, fill, width=1):
            for (x, y), (end_x, end_y) in zip(points, points[1:]):
                dx, dy = abs(end_x - x), -abs(end_y - y)
                sx, sy = (1 if x < end_x else -1), (1 if y < end_y else -1)
                error = dx + dy
                while True:
                    self.point((x, y), fill)
                    if (x, y) == (end_x, end_y):
                        break
                    doubled = error * 2
                    if doubled >= dy:
                        error += dy
                        x += sx
                    if doubled <= dx:
                        error += dx
                        y += sy

        def polygon(self, points, fill):
            for y in range(self.image.height):
                for x in range(self.image.width):
                    inside = False
                    for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
                        if (ay > y) != (by > y) and x < (bx - ax) * (y - ay) / (by - ay) + ax:
                            inside = not inside
                    if inside:
                        self.point((x, y), fill)
            self.line(points + points[:1], fill)


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets" / "icons"
PALETTE = {
    "shadow": "#111526", "border": "#777ba9", "panel": "#232b43",
    "glass": "#d0fff0", "shade": "#65c7ba", "water": "#368de2",
    "deep": "#265ba7", "foam": "#99e5ff", "gold": "#ffd477",
    "warm": "#f59b55", "white": "#ffffdc",
}


def icon32():
    image = Image.new("RGBA", (32, 32))
    draw = ImageDraw.Draw(image)
    def box(bounds, color):
        draw.rectangle(bounds, fill=PALETTE[color])
    draw.polygon([(5, 0), (26, 0), (26, 2), (29, 2), (29, 5), (31, 5),
                  (31, 26), (29, 26), (29, 29), (26, 29), (26, 31),
                  (5, 31), (5, 29), (2, 29), (2, 26), (0, 26),
                  (0, 5), (2, 5), (2, 2), (5, 2)], fill=PALETTE["shadow"])
    draw.polygon([(5, 2), (26, 2), (26, 4), (28, 4), (28, 6), (29, 6),
                  (29, 25), (27, 25), (27, 27), (25, 27), (25, 29),
                  (6, 29), (6, 27), (4, 27), (4, 25), (2, 25),
                  (2, 6), (4, 6), (4, 4), (5, 4)], fill=PALETTE["border"])
    box((4, 5, 27, 26), "panel")
    box((6, 3, 25, 28), "panel")
    box((6, 3, 13, 3), "shade")
    box((12, 5, 20, 6), "glass")
    box((13, 7, 14, 12), "glass")
    box((18, 7, 19, 12), "shade")
    draw.polygon([(13, 12), (14, 13), (11, 16), (11, 17), (9, 19),
                  (9, 24), (11, 26), (22, 26), (24, 24), (24, 19),
                  (22, 17), (22, 16), (19, 13), (19, 12)], fill=PALETTE["glass"])
    draw.polygon([(15, 12), (17, 12), (17, 14), (20, 17), (20, 18),
                  (22, 20), (22, 23), (21, 24), (12, 24), (11, 23),
                  (11, 20), (13, 18), (13, 17), (15, 14)], fill=PALETTE["panel"])
    box((13, 18, 17, 19), "foam")
    box((18, 19, 21, 20), "foam")
    box((12, 20, 21, 23), "water")
    box((14, 19, 17, 20), "water")
    box((13, 23, 21, 24), "deep")
    box((12, 20, 12, 22), "foam")
    box((18, 21, 19, 22), "gold")
    box((19, 23, 20, 23), "warm")
    box((16, 15, 17, 16), "gold")
    box((15, 10, 16, 11), "gold")
    box((23, 7, 25, 7), "gold")
    box((24, 6, 24, 8), "gold")
    box((6, 17, 7, 18), "shade")
    box((25, 24, 25, 25), "warm")
    return image


def icon16():
    image = Image.new("RGBA", (16, 16))
    draw = ImageDraw.Draw(image)
    draw.polygon([(2, 0), (13, 0), (15, 2), (15, 13), (13, 15),
                  (2, 15), (0, 13), (0, 2)], fill=PALETTE["shadow"])
    draw.rectangle((1, 2, 14, 13), fill=PALETTE["panel"])
    draw.rectangle((2, 1, 13, 14), fill=PALETTE["panel"])
    draw.rectangle((6, 2, 10, 2), fill=PALETTE["glass"])
    draw.line([(6, 3), (6, 6), (3, 10), (3, 12), (4, 13),
               (12, 13), (13, 12), (13, 10), (10, 6), (10, 3)],
              fill=PALETTE["glass"], width=1)
    draw.rectangle((5, 9, 11, 11), fill=PALETTE["water"])
    draw.rectangle((4, 11, 12, 12), fill=PALETTE["deep"])
    draw.rectangle((5, 9, 7, 9), fill=PALETTE["foam"])
    draw.point((8, 6), fill=PALETTE["gold"])
    draw.point((10, 11), fill=PALETTE["gold"])
    draw.point((12, 3), fill=PALETTE["gold"])
    return image


def generate():
    OUT.mkdir(parents=True, exist_ok=True)
    base = icon32()
    base.resize((64, 64), Image.Resampling.NEAREST).save(OUT / "matterbloom.png")
    images = [icon16()]
    images += [base.resize((size, size), Image.Resampling.NEAREST)
               if size != 48 else icon16().resize((48, 48), Image.Resampling.NEAREST)
               for size in (32, 48, 64, 128, 256)]
    payloads = []
    for image in images:
        stream = BytesIO()
        image.save(stream, format="PNG")
        payloads.append(stream.getvalue())
    offset = 6 + 16 * len(images)
    header = struct.pack("<HHH", 0, 1, len(images))
    entries = []
    for image, payload in zip(images, payloads):
        size = image.width
        entries.append(struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0,
                                   1, 32, len(payload), offset))
        offset += len(payload)
    (OUT / "matterbloom.ico").write_bytes(header + b"".join(entries) + b"".join(payloads))


if __name__ == "__main__":
    generate()
