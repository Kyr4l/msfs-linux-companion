// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// Retarget <in.dll> <out.dll> <from assembly> <to assembly>
//   writes <out.dll>: <in.dll> with its reference to <from> renamed <to> (same version and key).
// Retarget --refs <in.dll> [assembly]
//   lists the references, or the Microsoft.Xna types and members it uses (to check that <to> has them too).
// The game's graphics library has a name for each OS (MonoGame.Framework.Linux / Windows / MacOS.NetStandard, all 3.7, unsigned,
// built from the same source): a client DLL refers to one of them, and the game refuses it on the others.
using Mono.Cecil;

if (args.Length is 2 or 3 && args[0] == "--refs")
{
    using var m = ModuleDefinition.ReadModule(args[1]);
    if (args.Length == 2)
        foreach (var r in m.AssemblyReferences) Console.WriteLine($"{r.Name} {r.Version}");
    else
        foreach (var r in m.GetMemberReferences().Select(r => r.ToString()).Concat(m.GetTypeReferences().Where(t => t.Scope.Name == args[2]).Select(t => t.FullName)).Distinct().Order())
            if (r.Contains("Microsoft.Xna")) Console.WriteLine(r);
    return 0;
}
if (args.Length != 4)
{
    Console.Error.WriteLine("usage: Retarget <in.dll> <out.dll> <from assembly> <to assembly> | --refs <in.dll> [assembly]");
    return 2;
}
string input = args[0], output = args[1], from = args[2], to = args[3];
using (var module = ModuleDefinition.ReadModule(input, new ReaderParameters { InMemory = true }))
{
    var reference = module.AssemblyReferences.FirstOrDefault(r => r.Name == from);
    if (reference == null)
    {
        Console.Error.WriteLine($"{input} has no reference to {from}");
        return 1;
    }
    reference.Name = to;
    module.Write(output);
}
Console.WriteLine($"{Path.GetFileName(Path.GetDirectoryName(output))}/{Path.GetFileName(output)}: {from} -> {to}");
return 0;
