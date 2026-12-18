using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;
using System.Text;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;

namespace Csx.Harness
{
    public static class Program
    {
        private static int Usage()
        {
            Console.Error.WriteLine(
                "usage: csx-harness run <file.csx> --entry <name> [--repeat N]\n" +
                "       csx-harness compile <file.csx>\n" +
                "       csx-harness component <file.csx> --type <Type> --event <OnUpdate> [--set <Prop>=<value>]");
            return 2;
        }

        public static int Main(string[] args)
        {
            if (args.Length == 0)
                return Usage();
            try
            {
                switch (args[0])
                {
                    case "run": return Run(args);
                    case "compile": return Compile(args);
                    case "component": return Component(args);
                    default: return Usage();
                }
            }
            catch (Exception e)
            {
                Console.Error.WriteLine("csx-harness: " + e.Message);
                return 1;
            }
        }

        private static Assembly CompileFile(string path)
        {
            // The s&box script module imports Sandbox by default; the harness
            // has no such default, so it supplies the using explicitly.
            string source = "using Sandbox;\n" + File.ReadAllText(path);
            var tree = CSharpSyntaxTree.ParseText(source,
                new CSharpParseOptions(LanguageVersion.Default), path);

            var refs = new List<MetadataReference>();
            var tpa = (string)AppContext.GetData("TRUSTED_PLATFORM_ASSEMBLIES");
            foreach (string p in tpa.Split(Path.PathSeparator))
                if (File.Exists(p))
                    refs.Add(MetadataReference.CreateFromFile(p));
            refs.Add(MetadataReference.CreateFromFile(
                typeof(Sandbox.Component).Assembly.Location));

            var compilation = CSharpCompilation.Create("CsxHarness",
                new[] { tree }, refs,
                new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary,
                    optimizationLevel: OptimizationLevel.Debug,
                    allowUnsafe: false));
            using var ms = new MemoryStream();
            var result = compilation.Emit(ms);
            bool bad = false;
            foreach (var d in result.Diagnostics)
            {
                if (d.Severity == DiagnosticSeverity.Error)
                    bad = true;
                if (d.Severity == DiagnosticSeverity.Error ||
                    d.Severity == DiagnosticSeverity.Warning)
                    Console.Error.WriteLine(
                        (d.Severity == DiagnosticSeverity.Error ? "error " : "warning ") +
                        d.Id + ": " + d.GetMessage() + " " +
                        d.Location.GetLineSpan().StartLinePosition);
            }
            if (bad)
                return null;
            ms.Position = 0;
            var alc = new AssemblyLoadContext("csx", isCollectible: false);
            return alc.LoadFromStream(ms);
        }

        private static string Sanitize(string s)
        {
            var sb = new StringBuilder();
            foreach (char c in s)
                sb.Append(char.IsAsciiLetterOrDigit(c) ? c : '_');
            if (sb.Length == 0)
                sb.Append("anon");
            if (char.IsDigit(sb[0]))
                sb.Insert(0, '_');
            return sb.ToString();
        }

        private static string FormatValue(object v)
        {
            switch (v)
            {
                case null: return "void";
                case bool b: return b ? "true" : "false";
                case float f: return f.ToString("R", CultureInfo.InvariantCulture);
                case double d: return d.ToString("R", CultureInfo.InvariantCulture);
                case Int128 i: return i.ToString(CultureInfo.InvariantCulture);
                case UInt128 u: return u.ToString(CultureInfo.InvariantCulture);
                case IFormattable fm: return fm.ToString(null, CultureInfo.InvariantCulture);
                default: return v.ToString();
            }
        }

        private static object[] DefaultArgs(MethodInfo m)
        {
            return m.GetParameters().Select(p =>
                p.ParameterType.IsValueType
                    ? Activator.CreateInstance(p.ParameterType)
                    : null).ToArray();
        }

        private static string FlagValue(string[] args, string flag)
        {
            for (int i = 0; i + 1 < args.Length; ++i)
                if (args[i] == flag)
                    return args[i + 1];
            return null;
        }

        private static List<string> FlagValues(string[] args, string flag)
        {
            var list = new List<string>();
            for (int i = 0; i + 1 < args.Length; ++i)
                if (args[i] == flag)
                    list.Add(args[i + 1]);
            return list;
        }

        private static string Positional(string[] args)
        {
            for (int i = 1; i < args.Length; ++i)
            {
                if (args[i].StartsWith("--", StringComparison.Ordinal))
                {
                    if (args[i] == "--entry" || args[i] == "--repeat" ||
                        args[i] == "--type" || args[i] == "--event" ||
                        args[i] == "--set")
                        ++i;
                    continue;
                }
                return args[i];
            }
            return null;
        }

        private static int Compile(string[] args)
        {
            string file = Positional(args);
            if (file == null)
                return Usage();
            return CompileFile(file) == null ? 1 : 0;
        }

        private static int Run(string[] args)
        {
            string file = Positional(args);
            List<string> entries = FlagValues(args, "--entry");
            if (file == null || entries.Count == 0)
                return Usage();
            string repeatText = FlagValue(args, "--repeat");
            int repeat = repeatText == null
                ? 1
                : int.Parse(repeatText, CultureInfo.InvariantCulture);

            Assembly asm = CompileFile(file);
            if (asm == null)
                return 1;
            Type program = asm.GetTypes().FirstOrDefault(t => t.Name.EndsWith("Program"));
            var methods = new List<(string Entry, MethodInfo Method)>();
            foreach (string entry in entries)
            {
                MethodInfo method = program?.GetMethod(
                    "__Entry_" + Sanitize(entry),
                    BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static);
                if (method == null)
                {
                    Console.Error.WriteLine("csx-harness: no entry point: " + entry);
                    return 1;
                }
                methods.Add((entry, method));
            }

            for (int n = 0; n < repeat; ++n)
                foreach (var (entry, method) in methods)
                {
                    object[] callArgs = DefaultArgs(method);
                    try
                    {
                        object result = method.Invoke(null, callArgs);
                        if (method.ReturnType == typeof(void))
                            Console.WriteLine("ret " + entry);
                        else
                            Console.WriteLine("ret " + entry + " = " + FormatValue(result));
                    }
                    catch (TargetInvocationException tie)
                    {
                        Exception e = tie.InnerException ?? tie;
                        if (e.GetType().Name.EndsWith("HaltException"))
                        {
                            FieldInfo reason = e.GetType().GetField("Reason");
                            Console.WriteLine("HALT " + entry + " " + reason?.GetValue(e));
                        }
                        else
                        {
                            Console.WriteLine("EXCEPTION " + entry + " " +
                                e.GetType().Name + ": " + e.Message.Replace('\n', ' '));
                        }
                    }
                }
            return 0;
        }

        private static int Component(string[] args)
        {
            string file = Positional(args);
            string typeName = FlagValue(args, "--type");
            string eventName = FlagValue(args, "--event");
            if (file == null || typeName == null || eventName == null)
                return Usage();

            Assembly asm = CompileFile(file);
            if (asm == null)
                return 1;
            Type type = asm.GetTypes().FirstOrDefault(t =>
                t.Name == typeName || t.FullName == typeName);
            if (type == null)
            {
                Console.Error.WriteLine("csx-harness: no such type: " + typeName);
                return 1;
            }
            object instance = Activator.CreateInstance(type);
            foreach (string set in FlagValues(args, "--set"))
            {
                int eq = set.IndexOf('=');
                if (eq < 0)
                    return Usage();
                string name = set.Substring(0, eq);
                PropertyInfo prop = type.GetProperty(name);
                if (prop == null)
                {
                    Console.Error.WriteLine("csx-harness: no such property: " + name);
                    return 1;
                }
                prop.SetValue(instance, Convert.ChangeType(set.Substring(eq + 1),
                    prop.PropertyType, CultureInfo.InvariantCulture));
            }
            MethodInfo method = type.GetMethod(eventName,
                BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            if (method == null)
            {
                Console.Error.WriteLine("csx-harness: no such method: " + eventName);
                return 1;
            }
            method.Invoke(instance, DefaultArgs(method));
            Console.WriteLine("component " + type.Name + "." + eventName);
            foreach (PropertyInfo prop in type.GetProperties(
                         BindingFlags.Instance | BindingFlags.Public |
                         BindingFlags.NonPublic))
                if (prop.GetCustomAttribute<Sandbox.PropertyAttribute>(true) != null)
                    Console.WriteLine("export " + prop.Name + " = " +
                        FormatValue(prop.GetValue(instance)));
            return 0;
        }
    }
}
