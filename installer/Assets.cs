using System.Reflection;

namespace OfvrInstaller;

// Everything that goes into the ofvr mod folder: the embedded payload (including the VR assets that came from
// Half-Life: VR), the fixed Opposing Force maps and the player's own files patched for VR.
static class Assets
{
    // Files earlier versions installed that are no longer used, removed on update from both ofvr and ofvr_hd
    static readonly string[] Obsolete = [];

    public static void Install(string halfLifeDir, string modDir)
    {
        Directory.CreateDirectory(modDir);
        RemoveObsolete(modDir);
        RemoveObsolete(Path.Combine(halfLifeDir, "ofvr_hd"));

        Console.WriteLine("Mod files");
        ExtractPayload(modDir, halfLifeDir);

        Console.WriteLine("Maps from Opposing Force");
        Maps.Install(halfLifeDir, modDir);

        Console.WriteLine("HUD icons from Opposing Force");
        HudSprites.Install(halfLifeDir, modDir);

        Console.WriteLine("Options that do nothing in VR");
        OptionsLocks.Install(halfLifeDir, modDir);

        Console.WriteLine("NPC lines for VR");
        Sentences.Install(halfLifeDir, modDir);
    }

    // Embedded resource "payload/dlls/hl.dll" goes to "<mod>/dlls/hl.dll", and so on.
    // "halflife/openvr_api.dll" goes next to hl.exe, where Windows resolves client.dll's imports; likewise
    // "halflife/libopenvr_api.so" goes next to hl.sh, which puts that folder on LD_LIBRARY_PATH for client.so.
    // Each set of libraries (the mod's and the Half-Life folder's) is installed only for the game it is for:
    // native Linux Half-Life has no hl.exe, a Windows one (also under Proton) has no hl_linux. The other set is
    // removed if an earlier version or a switch between native and Proton left it.
    // "halflife/ofvr_hd/models/v_357.mdl" goes to the HD game folder next to the mod, "<Half-Life>/ofvr_hd/models/v_357.mdl".
    static void ExtractPayload(string modDir, string halfLifeDir)
    {
        var assembly = Assembly.GetExecutingAssembly();
        var names = assembly.GetManifestResourceNames();
        if (!names.Any(n => n.EndsWith("/hl.dll") || n.EndsWith("/hl.so")) ||
            !names.Any(n => n.EndsWith("/client.dll") || n.EndsWith("/client.so")))
        {
            Console.WriteLine("  warning: game DLLs are not embedded in this build, the mod will not start");
        }

        foreach (var name in names)
        {
            var normalized = name.Replace('\\', '/');
            var isHalfLifeRoot = normalized.StartsWith("halflife/");
            var relative = normalized[(isHalfLifeRoot ? "halflife/".Length : "payload/".Length)..];
            var target = Path.Combine(isHalfLifeRoot ? halfLifeDir : modDir, relative);
            var label = isHalfLifeRoot ? $"{relative} (Half-Life folder)" : relative;
            var engine = Path.GetExtension(relative) switch { ".dll" => "hl.exe", ".so" => "hl_linux", _ => null };
            if (engine is not null && !File.Exists(Path.Combine(halfLifeDir, engine)))
            {
                if (File.Exists(target))
                {
                    File.Delete(target);
                    Console.WriteLine($"  {label}: removed, it is for the other platform");
                }
                continue;
            }
            Console.WriteLine($"  {label}");

            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            using var source = assembly.GetManifestResourceStream(name)!;
            using var destination = File.Create(target);
            source.CopyTo(destination);
        }
    }

    static void RemoveObsolete(string modDir)
    {
        var count = 0;
        foreach (var relative in Obsolete)
        {
            var path = Path.Combine(modDir, relative);
            if (!File.Exists(path))
            {
                continue;
            }
            File.Delete(path);
            count++;

            var dir = Path.GetDirectoryName(path)!;
            if (!Directory.EnumerateFileSystemEntries(dir).Any())
            {
                Directory.Delete(dir);
            }
        }
        if (count > 0)
        {
            Console.WriteLine($"Removed {count} files earlier versions installed that are no longer used");
        }
    }
}
