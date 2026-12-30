// The project's C# scripts as the compiler sees them: those on disk, with the open ones as they are in the panel.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Xml.Linq;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Text;

namespace Ayana.CodeHelp;

/// <summary>The texts beside a library (Ayana.Engine.xml), read when the first one is asked for.</summary>
internal sealed class Texts(string file) : DocumentationProvider
{
    private readonly Lazy<Dictionary<string, string>> _members = new(() =>
    {
        var all = new Dictionary<string, string>();
        try
        {
            using var reader = System.Xml.XmlReader.Create(file);
            while (!reader.EOF)
                if (reader is { NodeType: System.Xml.XmlNodeType.Element, Name: "member" } && reader.GetAttribute("name") is { } name)
                    all[name] = "<member>" + reader.ReadInnerXml() + "</member>"; // which goes on to what's behind it
                else reader.Read();
        }
        catch (Exception e) when (e is System.Xml.XmlException or IOException) { }
        return all;
    });

    protected override string? GetDocumentationForSymbol(string documentationMemberID, System.Globalization.CultureInfo preferredCulture, System.Threading.CancellationToken cancellationToken) =>
        _members.Value.GetValueOrDefault(documentationMemberID, "");

    public override bool Equals(object? other) => other is Texts t && t.File == File;
    public override int GetHashCode() => File.GetHashCode();
    private string File { get; } = file;
}

internal sealed partial class Scripts
{
    // As in the project the editor writes for the build (CSharpScripts.cpp): implicit usings, nullable, unsafe.
    private const string Usings = """
        global using global::System;
        global using global::System.Collections.Generic;
        global using global::System.IO;
        global using global::System.Linq;
        global using global::System.Net.Http;
        global using global::System.Threading;
        global using global::System.Threading.Tasks;
        """;

    private static readonly SymbolDisplayFormat Name = SymbolDisplayFormat.MinimallyQualifiedFormat
        .WithMemberOptions(SymbolDisplayMemberOptions.IncludeParameters | SymbolDisplayMemberOptions.IncludeType | SymbolDisplayMemberOptions.IncludeContainingType | SymbolDisplayMemberOptions.IncludeRef | SymbolDisplayMemberOptions.IncludeConstantValue)
        .WithParameterOptions(SymbolDisplayParameterOptions.IncludeName | SymbolDisplayParameterOptions.IncludeType | SymbolDisplayParameterOptions.IncludeDefaultValue | SymbolDisplayParameterOptions.IncludeParamsRefOut);

    private static readonly SymbolDisplayFormat Short = Name
        .WithMemberOptions(SymbolDisplayMemberOptions.IncludeParameters | SymbolDisplayMemberOptions.IncludeType);

    private static readonly SymbolDisplayFormat Parameters = Name.WithMemberOptions(SymbolDisplayMemberOptions.IncludeParameters);

    private sealed class Script
    {
        public required SyntaxTree Tree;
        public DateTime Written;
        public int? Version; // open in the panel
    }

    private readonly string _project;
    private readonly CSharpParseOptions _parse = new(LanguageVersion.Latest, DocumentationMode.Parse);
    private readonly Dictionary<string, Script> _scripts = new();
    private CSharpCompilation _all;
    private long _looked;

    public Scripts(string project, string engine, string dotnet)
    {
        _project = Path.GetFullPath(project); // one way to write each path, as in Uri.LocalPath
        var references = new List<MetadataReference>();
        void Refer(string dll)
        {
            string xml = Path.ChangeExtension(dll, ".xml");
            references.Add(MetadataReference.CreateFromFile(dll, documentation: File.Exists(xml) ? new Texts(xml) : null));
        }
        string? pack = Program.Newest(Path.Combine(dotnet, "packs", "Microsoft.NETCore.App.Ref"));
        string of = pack is null ? "" : Path.Combine(pack, "ref", $"net{Environment.Version.Major}.0");
        // Without the reference pack, what runs is as good, only without its texts.
        if (!Directory.Exists(of)) of = System.Runtime.InteropServices.RuntimeEnvironment.GetRuntimeDirectory();
        foreach (string dll in Directory.GetFiles(of, "*.dll"))
        {
            string name = Path.GetFileName(dll);
            if (name.StartsWith("System.", StringComparison.Ordinal) || name is "netstandard.dll" or "mscorlib.dll" or "Microsoft.CSharp.dll" or "Microsoft.Win32.Primitives.dll" or "WindowsBase.dll")
                if (!name.Contains("Native", StringComparison.Ordinal)) Refer(dll);
        }
        if (File.Exists(engine)) Refer(engine);
        _all = CSharpCompilation.Create("Game", [CSharpSyntaxTree.ParseText(Usings, _parse)], references,
            new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary, allowUnsafe: true, nullableContextOptions: NullableContextOptions.Enable));
    }

    // --- The files ---

    private void Put(string path, string text, DateTime written, int? version)
    {
        SyntaxTree tree = CSharpSyntaxTree.ParseText(SourceText.From(text, Encoding.UTF8), _parse, path);
        if (_scripts.TryGetValue(path, out Script? old))
        {
            _all = _all.ReplaceSyntaxTree(old.Tree, tree);
            old.Tree = tree;
            old.Written = written;
            old.Version = version;
            return;
        }
        _all = _all.AddSyntaxTrees(tree);
        _scripts[path] = new Script { Tree = tree, Written = written, Version = version };
    }

    public void Open(string path, string text, int version)
    {
        if (_scripts.TryGetValue(path, out Script? s) && s.Version is not null && s.Tree.GetText().ToString() == text) s.Version = version;
        else Put(path, text, default, version);
    }

    public void Close(string path)
    {
        if (!_scripts.TryGetValue(path, out Script? s)) return;
        s.Version = null;
        s.Written = default;
        _looked = 0;
    }

    /// <summary>The scripts on disk are looked at again, at most once a second.</summary>
    private void Follow()
    {
        if (_looked != 0 && Environment.TickCount64 - _looked < 1000) return;
        _looked = Environment.TickCount64;
        var folders = new List<string> { Path.Combine(_project, "Assets") };
        string packages = Path.Combine(_project, "Packages");
        if (Directory.Exists(packages)) folders.AddRange(Directory.GetDirectories(packages).Select(d => Path.Combine(d, "Assets")));
        var there = new HashSet<string>();
        foreach (string path in folders.Where(Directory.Exists).SelectMany(d => Directory.EnumerateFiles(d, "*.cs", SearchOption.AllDirectories)))
        {
            there.Add(path);
            _scripts.TryGetValue(path, out Script? s);
            if (s?.Version is not null) continue;
            DateTime written = File.GetLastWriteTimeUtc(path);
            if (s is not null && s.Written == written) continue;
            try { Put(path, File.ReadAllText(path), written, null); }
            catch (IOException) { } // being written; next time
        }
        foreach (string gone in _scripts.Where(s => s.Value.Version is null && !there.Contains(s.Key)).Select(s => s.Key).ToList())
        {
            _all = _all.RemoveSyntaxTrees(_scripts[gone].Tree);
            _scripts.Remove(gone);
        }
    }

    private (SyntaxTree Tree, SemanticModel Model, int At)? Find(string path, int line, int column)
    {
        Follow();
        if (!_scripts.TryGetValue(path, out Script? s)) return null;
        SourceText text = s.Tree.GetText();
        if (line >= text.Lines.Count) return null;
        TextLine l = text.Lines[line];
        return (s.Tree, _all.GetSemanticModel(s.Tree), l.Start + Letters(l.ToString(), column));
    }

    private static int Letters(string line, int bytes)
    {
        int i = 0;
        for (int n = 0; i < line.Length && n < bytes;)
        {
            int wide = char.IsSurrogatePair(line, i) ? 2 : 1;
            n += Encoding.UTF8.GetByteCount(line.AsSpan(i, wide));
            i += wide;
        }
        return i;
    }

    private static JsonObject Position(SourceText text, int at)
    {
        TextLine l = text.Lines.GetLineFromPosition(at);
        return new JsonObject { ["line"] = l.LineNumber, ["character"] = Encoding.UTF8.GetByteCount(text.ToString(TextSpan.FromBounds(l.Start, Math.Min(at, l.End)))) };
    }

    private static JsonObject Range(SourceText text, TextSpan span) => new() { ["start"] = Position(text, span.Start), ["end"] = Position(text, span.End) };

    // --- What's wrong ---

    public JsonNode Check(string path)
    {
        Follow();
        Script s = _scripts[path];
        SourceText text = s.Tree.GetText();
        var all = new JsonArray();
        foreach (Diagnostic d in _all.GetSemanticModel(s.Tree).GetDiagnostics().Where(d => d.Severity >= DiagnosticSeverity.Warning && !d.IsSuppressed).OrderByDescending(d => d.Severity))
            all.Add(new JsonObject
            {
                ["range"] = Range(text, d.Location.SourceSpan), ["severity"] = d.Severity == DiagnosticSeverity.Error ? 1 : 2, ["code"] = d.Id, ["message"] = d.GetMessage()
            });
        return new JsonObject { ["uri"] = new Uri(path).AbsoluteUri, ["version"] = s.Version ?? 0, ["diagnostics"] = all };
    }

    // --- What could come next ---

    public JsonNode? Offers(string path, int line, int column)
    {
        if (Find(path, line, column) is not var (tree, model, at)) return null;
        SyntaxNode root = tree.GetRoot();
        SyntaxToken token = root.FindToken(Math.Max(at - 1, 0));
        if (token.SpanStart >= at) token = token.GetPreviousToken();
        if (InText(root, at)) return null;
        if (token.IsKind(SyntaxKind.IdentifierToken) || (SyntaxFacts.IsKeywordKind(token.Kind()) && token.Span.End == at)) token = token.GetPreviousToken(); // what's typed so far
        if (Names(root, at, token)) return null;
        var items = new JsonArray();

        INamespaceOrTypeSymbol? container = null;
        bool isStatic = false;
        ExpressionSyntax? before = token.Parent switch
        {
            MemberAccessExpressionSyntax m when m.OperatorToken == token => m.Expression,
            QualifiedNameSyntax q when q.DotToken == token => q.Left,
            MemberBindingExpressionSyntax b when b.OperatorToken == token => b.FirstAncestorOrSelf<ConditionalAccessExpressionSyntax>()?.Expression,
            _ => null,
        };
        if (token.IsKind(SyntaxKind.DotToken))
        {
            if (before is null) return null;
            SymbolInfo info = model.GetSymbolInfo(before);
            ISymbol? symbol = info.Symbol ?? info.CandidateSymbols.FirstOrDefault();
            if (symbol is INamespaceOrTypeSymbol named)
            {
                container = named;
                isStatic = true;
            }
            ITypeSymbol? type = model.GetTypeInfo(before).Type;
            // "Color.Red" where the member Color has the type Color is both.
            if (!isStatic) container = token.Parent is MemberBindingExpressionSyntax && type is INamedTypeSymbol { OriginalDefinition.SpecialType: SpecialType.System_Nullable_T } n ? n.TypeArguments[0] : type;
            if (container is null or IErrorTypeSymbol) return null;
        }
        else if (Overrides(token, model, at, items, tree)) return new JsonObject { ["items"] = items };

        var groups = model.LookupSymbols(at, container, includeReducedExtensionMethods: true)
            .Where(s => s.CanBeReferencedByName && Fits(s, container, isStatic) && Shown(s))
            .GroupBy(s => s.Name);
        foreach (IGrouping<string, ISymbol> g in groups)
        {
            ISymbol s = g.First();
            int more = g.Count(x => x is IMethodSymbol) - 1;
            string detail = s switch
            {
                IMethodSymbol m => m.ReturnType.ToMinimalDisplayString(model, at) + " " + m.ToDisplayString(Parameters) + (more > 0 ? $"  +{more}" : ""),
                IPropertySymbol p => p.Type.ToMinimalDisplayString(model, at),
                IFieldSymbol f => f.Type.ToMinimalDisplayString(model, at),
                ILocalSymbol l => l.Type.ToMinimalDisplayString(model, at),
                IParameterSymbol p => p.Type.ToMinimalDisplayString(model, at),
                IEventSymbol e => e.Type.ToMinimalDisplayString(model, at),
                INamedTypeSymbol t => t.TypeKind.ToString().ToLowerInvariant(),
                _ => "",
            };
            // The texts of all of .NET would take long; the ones here are the engine's, the project's, and those behind a dot.
            bool near = container is ITypeSymbol || s.ContainingAssembly?.Name is "Ayana.Engine" or "Game";
            items.Add(new JsonObject { ["label"] = s.Name, ["kind"] = Kind(s), ["detail"] = detail, ["documentation"] = near ? Doc(s) : "" });
        }
        if (container is null)
            foreach (SyntaxKind k in SyntaxFacts.GetReservedKeywordKinds().Concat([SyntaxKind.VarKeyword, SyntaxKind.AsyncKeyword, SyntaxKind.AwaitKeyword, SyntaxKind.NameOfKeyword, SyntaxKind.WhenKeyword, SyntaxKind.YieldKeyword, SyntaxKind.RecordKeyword, SyntaxKind.PartialKeyword, SyntaxKind.GetKeyword, SyntaxKind.SetKeyword]))
                items.Add(new JsonObject { ["label"] = SyntaxFacts.GetText(k), ["kind"] = 14 });
        return new JsonObject { ["items"] = items };
    }

    /// <summary>"float sp": a new name, behind its type.</summary>
    private static bool Names(SyntaxNode root, int at, SyntaxToken before)
    {
        SyntaxToken word = root.FindToken(Math.Max(at - 1, 0));
        if (!word.IsKind(SyntaxKind.IdentifierToken) || word.SpanStart >= at) return false;
        return word.Parent is VariableDeclaratorSyntax v && v.Identifier == word || word.Parent is ParameterSyntax p && p.Identifier == word && p.Type is not null
            || word.Parent is SingleVariableDesignationSyntax or ForEachStatementSyntax && before.Parent is not null && !before.IsKind(SyntaxKind.InKeyword) && word.Parent is not IdentifierNameSyntax;
    }

    private static bool Fits(ISymbol s, INamespaceOrTypeSymbol? container, bool isStatic)
    {
        if (container is not ITypeSymbol) return true;
        if (s is INamedTypeSymbol) return isStatic;
        if (s is IMethodSymbol { MethodKind: MethodKind.ReducedExtension }) return !isStatic;
        return s.IsStatic == isStatic;
    }

    private static bool Shown(ISymbol s) => !s.GetAttributes().Any(a =>
        a.AttributeClass?.Name == "ObsoleteAttribute" || (a.AttributeClass?.Name == "EditorBrowsableAttribute" && a.ConstructorArguments is [{ Value: 1 }]));

    /// <summary>Between a class's members: the engine's functions that the class can have, whole ("OnUpdate").</summary>
    private static bool Overrides(SyntaxToken token, SemanticModel model, int at, JsonArray items, SyntaxTree tree)
    {
        bool after = token.IsKind(SyntaxKind.OverrideKeyword); // "override" is there already
        SyntaxNode? node = token.Parent;
        TypeDeclarationSyntax? type = node?.FirstAncestorOrSelf<TypeDeclarationSyntax>();
        if (type is null || type.OpenBraceToken.SpanStart > token.SpanStart || token == type.CloseBraceToken) return false;
        bool begins = token == type.OpenBraceToken || type.Members.Any(m => m.GetLastToken() == token) ||
                      token.IsKind(SyntaxKind.PublicKeyword) || token.IsKind(SyntaxKind.ProtectedKeyword);
        if (!after && !begins) return false;
        if (model.GetDeclaredSymbol(type) is not INamedTypeSymbol symbol) return false;
        string line = tree.GetText().Lines.GetLineFromPosition(at).ToString();
        bool isPublic = Regex.IsMatch(line, @"\bpublic\b"), isProtected = Regex.IsMatch(line, @"\bprotected\b");
        var has = symbol.GetMembers().OfType<IMethodSymbol>().Where(m => m.IsOverride).Select(m => m.Name).ToHashSet();
        for (INamedTypeSymbol? t = symbol.BaseType; t is not null; t = t.BaseType)
            foreach (IMethodSymbol m in t.GetMembers().OfType<IMethodSymbol>().Where(m => (m.IsVirtual || m.IsAbstract || m.IsOverride) && !m.IsSealed && m.MethodKind == MethodKind.Ordinary && m.DeclaredAccessibility is Accessibility.Public or Accessibility.Protected))
            {
                if (m.Name == "Finalize" || !has.Add(m.Name)) continue;
                string returns = m.ReturnType.ToMinimalDisplayString(model, at);
                string how = after || isPublic || isProtected ? "" : m.DeclaredAccessibility == Accessibility.Public ? "public " : "protected ";
                items.Add(new JsonObject
                {
                    ["label"] = m.Name, ["kind"] = 2, ["detail"] = "override " + m.ToDisplayString(Parameters), ["documentation"] = Doc(m),
                    ["insertText"] = $"{how}{(after ? "" : "override ")}{returns} {m.Name}({string.Join(", ", m.Parameters.Select(p => p.ToMinimalDisplayString(model, at)))})\n{{\n\t$0\n}}",
                });
            }
        return after; // else other members can begin here as well
    }

    private static bool InText(SyntaxNode root, int at)
    {
        SyntaxTrivia t = root.FindTrivia(Math.Max(at - 1, 0));
        if (t.Kind() is SyntaxKind.SingleLineCommentTrivia or SyntaxKind.MultiLineCommentTrivia or SyntaxKind.SingleLineDocumentationCommentTrivia) return true;
        SyntaxToken k = root.FindToken(Math.Max(at - 1, 0));
        return k.SpanStart < at && at <= k.Span.End && (k.Kind() is SyntaxKind.StringLiteralToken or SyntaxKind.CharacterLiteralToken or SyntaxKind.InterpolatedStringTextToken or SyntaxKind.NumericLiteralToken);
    }

    private static int Kind(ISymbol s) => s switch // the protocol's numbers
    {
        IMethodSymbol => 2,
        IPropertySymbol => 10,
        IFieldSymbol { IsConst: true } => 21,
        IFieldSymbol => 5,
        INamespaceSymbol => 9,
        INamedTypeSymbol { TypeKind: TypeKind.Enum } => 13,
        INamedTypeSymbol { TypeKind: TypeKind.Struct } => 22,
        INamedTypeSymbol { TypeKind: TypeKind.Interface } => 8,
        ITypeSymbol => 7,
        _ => 6,
    };

    // --- What a name is ---

    private ISymbol? SymbolAt(string path, int line, int column, out TextSpan span, out SyntaxTree? tree)
    {
        span = default;
        tree = null;
        if (Find(path, line, column) is not var (t, model, at)) return null;
        tree = t;
        SyntaxToken token = t.GetRoot().FindToken(at);
        if (!token.IsKind(SyntaxKind.IdentifierToken) && token.SpanStart == at) token = t.GetRoot().FindToken(Math.Max(at - 1, 0));
        if (token.Parent is null || at < token.SpanStart || at > token.Span.End) return null;
        span = token.Span;
        if (!token.IsKind(SyntaxKind.IdentifierToken) && token.Parent is not PredefinedTypeSyntax && !token.IsKind(SyntaxKind.ThisKeyword) && !token.IsKind(SyntaxKind.BaseKeyword)) return null;
        if (model.GetDeclaredSymbol(token.Parent) is { } declared) return declared;
        SymbolInfo info = model.GetSymbolInfo(token.Parent);
        ISymbol? symbol = info.Symbol ?? info.CandidateSymbols.FirstOrDefault();
        return symbol ?? (token.Text == "var" ? model.GetTypeInfo(token.Parent).Type : null);
    }

    public JsonNode? Hover(string path, int line, int column)
    {
        if (SymbolAt(path, line, column, out TextSpan span, out SyntaxTree? tree) is not { } s || s is IErrorTypeSymbol) return null;
        string title = s is INamedTypeSymbol t ? $"{t.TypeKind.ToString().ToLowerInvariant()} {t.ToDisplayString(Name)}" : s.ToDisplayString(Name);
        return new JsonObject { ["title"] = title, ["doc"] = Doc(s), ["range"] = Range(tree!.GetText(), span) };
    }

    public JsonNode? Place(string path, int line, int column)
    {
        ISymbol? s = SymbolAt(path, line, column, out _, out _);
        if (s is IMethodSymbol { ReducedFrom: { } from }) s = from;
        Location? l = s?.OriginalDefinition.Locations.FirstOrDefault(x => x.IsInSource);
        if (l?.SourceTree is not { FilePath.Length: > 0 } tree) return null;
        return new JsonArray(new JsonObject { ["uri"] = new Uri(tree.FilePath).AbsoluteUri, ["range"] = Range(tree.GetText(), l.SourceSpan) });
    }

    // --- What a call takes ---

    public JsonNode? Call(string path, int line, int column)
    {
        if (Find(path, line, column) is not var (tree, model, at)) return null;
        SyntaxToken token = tree.GetRoot().FindToken(Math.Max(at - 1, 0));
        BaseArgumentListSyntax? list = token.Parent?.AncestorsAndSelf().TakeWhile(n => n is not BlockSyntax and not StatementSyntax)
            .OfType<BaseArgumentListSyntax>().FirstOrDefault(a => a.SpanStart < at && (a.Span.End > at || a.GetLastToken().IsMissing || a.GetLastToken().SpanStart >= at));
        if (list?.Parent is null) return null;
        SyntaxNode called = list.Parent is InvocationExpressionSyntax i ? i.Expression : list.Parent;
        var choices = model.GetMemberGroup(called).OfType<IMethodSymbol>().ToList();
        if (choices.Count == 0)
        {
            SymbolInfo info = model.GetSymbolInfo(list.Parent);
            choices = (info.Symbol is { } one ? [one] : info.CandidateSymbols).OfType<IMethodSymbol>().ToList();
            if (choices is [{ MethodKind: MethodKind.Constructor } c]) choices = c.ContainingType.InstanceConstructors.ToList();
        }
        if (choices.Count == 0) return null;
        int active = list.Arguments.GetSeparators().Count(c => c.SpanStart < at);
        IMethodSymbol best = model.GetSymbolInfo(list.Parent).Symbol as IMethodSymbol is { } sure && sure.Parameters.Length > active
            ? sure
            : choices.OrderBy(c => c.Parameters.Length).FirstOrDefault(c => c.Parameters.Length > active) ?? choices.MaxBy(c => c.Parameters.Length)!;
        string label = best.ToDisplayString(Short) + (choices.Count > 1 ? $"  +{choices.Count - 1}" : "");
        if (best.Parameters is [.., { IsParams: true }]) active = Math.Min(active, best.Parameters.Length - 1);
        return new JsonObject { ["signatures"] = new JsonArray(new JsonObject { ["label"] = label, ["documentation"] = Doc(best) }), ["activeSignature"] = 0, ["activeParameter"] = active };
    }

    // --- The texts ---

    private static string Doc(ISymbol s)
    {
        string? xml = (s is IMethodSymbol { ReducedFrom: { } from } ? from : s).OriginalDefinition.GetDocumentationCommentXml();
        if (string.IsNullOrWhiteSpace(xml)) return "";
        try
        {
            XElement root = XElement.Parse(xml.TrimStart().StartsWith("<member", StringComparison.Ordinal) ? xml : $"<member>{xml}</member>");
            if (root.Element("summary") is not { } summary) return "";
            var text = new StringBuilder();
            foreach (XNode n in summary.DescendantNodes())
                if (n is XText t) text.Append(t.Value);
                else if (n is XElement e && !e.Nodes().Any() && (e.Attribute("cref") ?? e.Attribute("name") ?? e.Attribute("langword")) is { } a) text.Append(Regex.Replace(a.Value, @"^\w:|\(.*$", "").Split('.')[^1]);
            return Spaces().Replace(text.ToString(), " ").Trim();
        }
        catch (System.Xml.XmlException) { return ""; }
    }

    [GeneratedRegex(@"\s+")] private static partial Regex Spaces();
}
