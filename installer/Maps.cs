namespace OfvrInstaller;

// Opposing Force's maps are standard BSPs that the mod loads from gearbox through fallback_dir. The few that
// Opposing Force Updated fixes come with a "maps/<name>.ent" file in the payload: those maps are copied from
// gearbox into the mod folder with their entities replaced, the same thing Opposing Force Updated's installer
// does (of0a0 and of4a4).
static class Maps
{
    public static void Install(string halfLifeDir, string modDir)
    {
        var sourceDir = Path.Combine(halfLifeDir, "gearbox", "maps");
        var targetDir = Path.Combine(modDir, "maps");
        Directory.CreateDirectory(targetDir);

        var fixedMaps = 0;
        foreach (var entFile in Directory.GetFiles(targetDir, "*.ent"))
        {
            var name = Path.GetFileNameWithoutExtension(entFile);
            var map = Path.Combine(sourceDir, name + ".bsp");
            if (!File.Exists(map))
            {
                Console.WriteLine($"  warning: {name}.bsp not found; verify Opposing Force's files in Steam");
                continue;
            }

            try
            {
                ReplaceEntities(map, Path.Combine(targetDir, name + ".bsp"), File.ReadAllBytes(entFile));
            }
            catch (Exception ex) when (ex is ArgumentException or IndexOutOfRangeException)
            {
                // A truncated download: offsets point outside the file.
                Console.WriteLine($"  warning: {name}.bsp is damaged and was skipped; verify Opposing Force's files in Steam");
                continue;
            }
            fixedMaps++;
            Console.WriteLine($"  {name}.bsp: entities replaced from {name}.ent");
        }
        Console.WriteLine($"  {fixedMaps} maps fixed");
    }

    static void ReplaceEntities(string sourcePath, string targetPath, byte[] entities)
    {
        var data = File.ReadAllBytes(sourcePath);

        // Append the new entity text, null terminated, and point lump 0 (entities) at it. The old text stays as dead bytes.
        var offset = data.Length;
        Array.Resize(ref data, data.Length + entities.Length + 1);
        entities.CopyTo(data, offset);
        data[^1] = 0;

        BitConverter.GetBytes(offset).CopyTo(data, 4);
        BitConverter.GetBytes(entities.Length + 1).CopyTo(data, 8);
        File.WriteAllBytes(targetPath, data);
    }
}
