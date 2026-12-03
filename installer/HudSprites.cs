using System.IO.Compression;
using System.Text;

namespace OfvrInstaller;

// The VR HUD never draws the HUD sprites themselves: it draws textures/hud/<sheet>.png instead. The payload has
// the Half-Life sheets; Opposing Force adds its own (weapon icons, night vision and more), which are converted
// here from the player's gearbox/sprites/640hud*.spr. Sheets Opposing Force also has replace the payload's.
static class HudSprites
{
    public static void Install(string halfLifeDir, string modDir)
    {
        var spritesDir = Path.Combine(halfLifeDir, "gearbox", "sprites");
        if (!Directory.Exists(spritesDir))
        {
            Console.WriteLine("  warning: gearbox/sprites not found, Opposing Force HUD icons will be missing");
            return;
        }

        var hudDir = Path.Combine(modDir, "textures", "hud");
        Directory.CreateDirectory(hudDir);
        foreach (var path in Directory.GetFiles(spritesDir, "640hud*.spr").OrderBy(p => p, StringComparer.OrdinalIgnoreCase))
        {
            var name = Path.GetFileNameWithoutExtension(path).ToLowerInvariant();
            try
            {
                var (width, height, rgb) = ReadFirstFrame(File.ReadAllBytes(path));
                var (outWidth, outHeight, outRgb) = StretchToPowerOfTwo(width, height, rgb);
                File.WriteAllBytes(Path.Combine(hudDir, name + ".png"), EncodePng(outWidth, outHeight, outRgb));
                Console.WriteLine($"  textures/hud/{name}.png");
            }
            catch (Exception e) when (e is InvalidDataException or EndOfStreamException)
            {
                Console.WriteLine($"  warning: {name}.spr skipped: {e.Message}");
            }
        }
    }

    // Half-Life sprite (IDSP version 2): 40 byte header, palette, then frames. HUD sheets have one frame.
    static (int Width, int Height, byte[] Rgb) ReadFirstFrame(byte[] data)
    {
        using var reader = new BinaryReader(new MemoryStream(data));
        if (Encoding.ASCII.GetString(reader.ReadBytes(4)) != "IDSP" || reader.ReadInt32() != 2)
            throw new InvalidDataException("not a Half-Life sprite");
        reader.ReadBytes(32); // type, texture format, radius, max size, frame count, beam length, sync type

        int colors = reader.ReadInt16();
        if (colors <= 0 || colors > 256)
            throw new InvalidDataException("bad palette");
        var palette = reader.ReadBytes(colors * 3);

        if (reader.ReadInt32() != 0)
            throw new InvalidDataException("first frame is a frame group");
        reader.ReadBytes(8); // origin
        int width = reader.ReadInt32();
        int height = reader.ReadInt32();
        if (width <= 0 || height <= 0 || width > 4096 || height > 4096)
            throw new InvalidDataException("bad frame size");
        var pixels = reader.ReadBytes(width * height);
        if (pixels.Length != width * height)
            throw new EndOfStreamException("frame is cut off");

        var rgb = new byte[width * height * 3];
        for (int i = 0; i < pixels.Length; i++)
        {
            int index = pixels[i] < colors ? pixels[i] : 0;
            rgb[i * 3] = palette[index * 3];
            rgb[i * 3 + 1] = palette[index * 3 + 1];
            rgb[i * 3 + 2] = palette[index * 3 + 2];
        }
        return (width, height, rgb);
    }

    // Like the payload's sheets (640hud7 is 256x128 as a sprite, 256x256 as a PNG). The game maps HUD coordinates
    // through the sprite's size, so any stretch of the whole sheet draws right.
    static (int Width, int Height, byte[] Rgb) StretchToPowerOfTwo(int width, int height, byte[] rgb)
    {
        int size = 1;
        while (size < Math.Max(width, height))
            size *= 2;
        if (size == width && size == height)
            return (width, height, rgb);

        var result = new byte[size * size * 3];
        for (int y = 0; y < size; y++)
        {
            int sy = y * height / size;
            for (int x = 0; x < size; x++)
            {
                int sx = x * width / size;
                Array.Copy(rgb, (sy * width + sx) * 3, result, (y * size + x) * 3, 3);
            }
        }
        return (size, size, result);
    }

    static byte[] EncodePng(int width, int height, byte[] rgb)
    {
        var raw = new MemoryStream();
        using (var zlib = new ZLibStream(raw, CompressionLevel.Optimal, leaveOpen: true))
        {
            for (int y = 0; y < height; y++)
            {
                zlib.WriteByte(0); // no filter
                zlib.Write(rgb, y * width * 3, width * 3);
            }
        }

        var png = new MemoryStream();
        png.Write([0x89, (byte)'P', (byte)'N', (byte)'G', 0x0D, 0x0A, 0x1A, 0x0A]);
        var header = new byte[13];
        WriteBigEndian(header, 0, width);
        WriteBigEndian(header, 4, height);
        header[8] = 8; // bit depth
        header[9] = 2; // RGB
        WriteChunk(png, "IHDR", header);
        WriteChunk(png, "IDAT", raw.ToArray());
        WriteChunk(png, "IEND", []);
        return png.ToArray();
    }

    static void WriteChunk(Stream stream, string type, byte[] data)
    {
        var length = new byte[4];
        WriteBigEndian(length, 0, data.Length);
        stream.Write(length);
        var typeBytes = Encoding.ASCII.GetBytes(type);
        stream.Write(typeBytes);
        stream.Write(data);
        var crc = new byte[4];
        WriteBigEndian(crc, 0, (int)Crc32(typeBytes, data));
        stream.Write(crc);
    }

    static void WriteBigEndian(byte[] buffer, int offset, int value)
    {
        buffer[offset] = (byte)(value >> 24);
        buffer[offset + 1] = (byte)(value >> 16);
        buffer[offset + 2] = (byte)(value >> 8);
        buffer[offset + 3] = (byte)value;
    }

    static uint Crc32(byte[] first, byte[] second)
    {
        uint crc = 0xFFFFFFFF;
        foreach (var part in new[] { first, second })
        {
            foreach (var b in part)
            {
                crc ^= b;
                for (int k = 0; k < 8; k++)
                    crc = (crc & 1) != 0 ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
            }
        }
        return ~crc;
    }
}
