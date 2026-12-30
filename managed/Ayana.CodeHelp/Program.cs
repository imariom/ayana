// Talks to the editor over its input and output, in the Language Server Protocol, the part of it that the Code panel uses. Places are
// counted in bytes ("utf-8"), as in the panel.
//
//   dotnet Ayana.CodeHelp.dll PROJECT ENGINE_DLL

using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading;

namespace Ayana.CodeHelp;

internal static class Program
{
    private static int Main(string[] args)
    {
        if (args.Length < 2)
        {
            Console.Error.WriteLine("usage: dotnet Ayana.CodeHelp.dll PROJECT ENGINE_DLL");
            return 2;
        }
        // <dotnet>/shared/Microsoft.NETCore.App/11.0.1/ -> <dotnet>; the newest SDK for this .NET has the compiler.
        string root = Path.GetFullPath(Path.Combine(RuntimeEnvironment.GetRuntimeDirectory(), "..", "..", ".."));
        string? roslyn = Newest(Path.Combine(root, "sdk"));
        if (roslyn is null)
        {
            Console.Error.WriteLine("no .NET SDK in " + root);
            return 3;
        }
        roslyn = Path.Combine(roslyn, "Roslyn", "bincore");
        AssemblyLoadContext.Default.Resolving += (context, name) =>
        {
            string file = Path.Combine(roslyn, name.Name + ".dll");
            return File.Exists(file) ? context.LoadFromAssemblyPath(file) : null;
        };
        return Serve(args[0], args[1], root);
    }

    /// <summary>The folder of the newest version that belongs to the .NET this runs on.</summary>
    internal static string? Newest(string folder)
    {
        if (!Directory.Exists(folder)) return null;
        return Directory.GetDirectories(folder)
            .Select(d => (Path: d, Version: Version.TryParse(Path.GetFileName(d).Split('-')[0], out Version? v) ? v : new Version()))
            .Where(d => d.Version.Major == Environment.Version.Major)
            .OrderByDescending(d => d.Version).Select(d => d.Path).FirstOrDefault();
    }

    [MethodImpl(MethodImplOptions.NoInlining)] // the compiler library is found only after Main has said where
    private static int Serve(string project, string engine, string dotnet)
    {
        using Stream input = Console.OpenStandardInput(), output = Console.OpenStandardOutput();
        using var asked = new BlockingCollection<JsonNode>();
        var reader = new Thread(() =>
        {
            try
            {
                while (Read(input) is { } m) asked.Add(m);
            }
            catch (Exception e) when (e is IOException or System.Text.Json.JsonException) { }
            asked.CompleteAdding(); // the editor is gone
        }) { IsBackground = true };
        reader.Start();

        var help = new Scripts(project, engine, dotnet);
        var toCheck = new HashSet<string>();
        while (true)
        {
            // What's wrong is looked for once nothing else is asked: it takes longest.
            if (!asked.TryTake(out JsonNode? m, toCheck.Count > 0 ? 0 : Timeout.Infinite))
            {
                if (asked.IsCompleted) return 0;
                if (toCheck.Count == 0) continue;
                string path = toCheck.First();
                toCheck.Remove(path);
                JsonNode found;
                try { found = help.Check(path); }
                catch (Exception e) { Console.Error.WriteLine(e); continue; }
                Send(output, new JsonObject { ["method"] = "textDocument/publishDiagnostics", ["params"] = found });
                continue;
            }
            string method = (string?)m["method"] ?? "";
            JsonNode? id = m["id"], p = m["params"];
            if (method == "exit") return 0;
            JsonNode? result = null;
            try
            {
                string file = p?["textDocument"]?["uri"] is { } uri ? new Uri((string)uri!).LocalPath : "";
                int line = (int?)p?["position"]?["line"] ?? 0, column = (int?)p?["position"]?["character"] ?? 0;
                switch (method)
                {
                    case "initialize":
                        result = new JsonObject { ["capabilities"] = new JsonObject { ["positionEncoding"] = "utf-8", ["textDocumentSync"] = 1 } };
                        break;
                    case "textDocument/didOpen":
                        help.Open(file, (string)p!["textDocument"]!["text"]!, (int)p["textDocument"]!["version"]!);
                        toCheck.Add(file);
                        break;
                    case "textDocument/didChange":
                        help.Open(file, (string)p!["contentChanges"]![0]!["text"]!, (int)p["textDocument"]!["version"]!);
                        toCheck.Add(file);
                        break;
                    case "textDocument/didClose": help.Close(file); break;
                    case "textDocument/completion": result = help.Offers(file, line, column); break;
                    case "textDocument/hover": result = help.Hover(file, line, column); break;
                    case "textDocument/signatureHelp": result = help.Call(file, line, column); break;
                    case "textDocument/definition": result = help.Place(file, line, column); break;
                }
            }
            catch (Exception e)
            {
                Console.Error.WriteLine(e); // half a script can be anything; the next question is another one
            }
            if (id is not null) Send(output, new JsonObject { ["id"] = id.DeepClone(), ["result"] = result });
        }
    }

    private static JsonNode? Read(Stream input)
    {
        int length = 0;
        while (true)
        {
            var line = new StringBuilder();
            int b;
            while ((b = input.ReadByte()) != '\n')
            {
                if (b < 0) return null;
                if (b != '\r') line.Append((char)b);
            }
            if (line.Length == 0) break;
            string s = line.ToString();
            if (s.StartsWith("Content-Length:", StringComparison.OrdinalIgnoreCase)) length = int.Parse(s.AsSpan(15));
        }
        byte[] body = new byte[length];
        input.ReadExactly(body);
        return JsonNode.Parse(body);
    }

    private static void Send(Stream output, JsonObject message)
    {
        message["jsonrpc"] = "2.0";
        byte[] body = Encoding.UTF8.GetBytes(message.ToJsonString());
        output.Write(Encoding.ASCII.GetBytes($"Content-Length: {body.Length}\r\n\r\n"));
        output.Write(body);
        output.Flush();
    }
}
