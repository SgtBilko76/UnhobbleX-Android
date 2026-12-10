using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace UnhobbleX
{
    // Mafia II (Classic) keeps its options in %LOCALAPPDATA%\2K Games\Mafia II\Saves\<id>\profile.dat: a header ('PRFL', version 0x16, 'EOHD', -1)
    // and then, from bit 640, the value of every node of the game-params tree in schema order. The bits run least significant first; an int takes
    // as many bits as its range needs (value - min), a bool one bit, a float 32, an int64 64 and a string its bytes up to the 0. The tree (names,
    // types, ranges) is the game's edit\tables\gameparams.bin: per node a 4-bit type, a 32-bit field, the name, then per type the range and default;
    // folders end with type 8. tools/SceneDisplay.ps1 has the same parser for the scenes' fullscreen graphics; this one reads or sets one option.
    // The Public Demo writes the same profile; its gameparams.bin differs in bytes but has the same layout. Anything unexpected throws before a
    // byte is written.
    static class Mafia2Profile
    {
        sealed class Bits
        {
            public readonly byte[] Data; public long Pos;
            public Bits(byte[] data, long pos) { Data = data; Pos = pos; }
            public ulong Read(int n)
            {
                if (Pos + n > (long)Data.Length * 8) throw new InvalidDataException("Read past the end of the file.");
                ulong v = 0;
                for (int i = 0; i < n; i++, Pos++) if (((Data[Pos >> 3] >> (int)(Pos & 7)) & 1) != 0) v |= 1UL << i;
                return v;
            }
            public string Str()
            {
                var s = new StringBuilder();
                for (;;) { int c = (int)Read(8); if (c == 0) return s.ToString(); if (s.Length > 4096) throw new InvalidDataException("Unterminated string."); s.Append((char)c); }
            }
            public void Write(long pos, int n, ulong v)
            {
                for (int i = 0; i < n; i++, pos++)
                {
                    int mask = 1 << (int)(pos & 7);
                    if (((v >> i) & 1) != 0) Data[pos >> 3] |= (byte)mask; else Data[pos >> 3] &= (byte)~mask;
                }
            }
        }
        sealed class Node { public int Type; public string Path; public int Min, Max, Bits; public readonly List<Node> Kids = new List<Node>(); }
        sealed class Value { public long Pos; public int Bits, Min, Max; public long Number; public string Text; }

        static int BitsFor(uint range) { int i = 1; while (i < 32 && ((1u << i) - 1) < range) i++; return i; }
        static Node Schema(Bits b, string parent)
        {
            int t = (int)b.Read(4);
            if (t == 8) return null;
            var n = new Node { Type = t }; b.Read(32); string name = b.Str(); n.Path = parent.Length > 0 ? parent + "." + name : name;
            switch (t)
            {
                case 5: case 6: for (;;) { Node k = Schema(b, n.Path); if (k == null) break; n.Kids.Add(k); } break;
                case 0: b.Read(1); break;
                case 1: case 4: n.Min = (int)(uint)b.Read(32); n.Max = (int)(uint)b.Read(32); n.Bits = BitsFor((uint)(n.Max - n.Min)); b.Read(n.Bits); break;
                case 2: { b.Read(32); b.Read(32); b.Read(32); uint step = (uint)b.Read(32); if (step != 0 && step != 0x80000000u) throw new InvalidDataException("Stepped float " + n.Path + " is not supported."); break; }
                case 3: b.Read(32); b.Str(); break;
                case 7: b.Read(64); b.Read(64); b.Read(64); break;
                default: throw new InvalidDataException("Unknown game-params node type " + t + ".");
            }
            return n;
        }
        static void Values(Bits b, Node n, Dictionary<string, Value> into)
        {
            if (n.Type == 5 || n.Type == 6) { foreach (Node k in n.Kids) Values(b, k, into); return; }
            var v = new Value { Pos = b.Pos, Min = n.Min, Max = n.Max };
            switch (n.Type)
            {
                case 0: v.Bits = 1; v.Max = 1; v.Number = (long)b.Read(1); break;
                case 1: case 4: v.Bits = n.Bits; v.Number = n.Min + (long)b.Read(n.Bits); break;
                case 2: b.Read(32); break;
                case 3: v.Text = b.Str(); break;
                case 7: b.Read(64); break;
            }
            into[n.Path] = v;
        }

        // The profile's values read against the game's schema, after checking that the two belong together.
        static Dictionary<string, Value> Load(string profile, string gameParams, out byte[] data, out Bits bits)
        {
            byte[] schemaBytes = File.ReadAllBytes(gameParams);
            var sb = new Bits(schemaBytes, 0); Node root = Schema(sb, "");
            if (root == null || root.Path != "gameparams" || sb.Pos + 8 < (long)schemaBytes.Length * 8) throw new InvalidDataException("gameparams.bin was not recognised.");
            data = File.ReadAllBytes(profile);
            if (data.Length < 0x60 || Encoding.ASCII.GetString(data, 0, 4) != "PRFL" || BitConverter.ToInt32(data, 4) != 0x16 || Encoding.ASCII.GetString(data, 0x48, 4) != "EOHD" || BitConverter.ToInt32(data, 0x4C) != -1)
                throw new InvalidDataException("profile.dat header was not recognised.");
            bits = new Bits(data, 640); var values = new Dictionary<string, Value>(); Values(bits, root, values);
            string headerName = Encoding.ASCII.GetString(data, 0x10, 32).TrimEnd('\0');
            Value pn;
            if (!values.TryGetValue("gameparams.ProfileName", out pn) || pn.Text != headerName) throw new InvalidDataException("profile.dat does not match gameparams.bin.");
            return values;
        }
        static Value Option(Dictionary<string, Value> values, string name)
        {
            Value v;
            if (!values.TryGetValue("gameparams.Options.VideoSettings." + name, out v) || v.Bits == 0) throw new InvalidDataException("Option " + name + " is missing.");
            if (v.Number < v.Min || v.Number > v.Max) throw new InvalidDataException("Option " + name + " has an unexpected value " + v.Number + ".");
            return v;
        }

        // A video option's value, for example "ApexPhysx": 0 off, 1 medium, 2 high.
        public static int Read(string profile, string gameParams, string name)
        {
            byte[] data; Bits bits;
            return (int)Option(Load(profile, gameParams, out data, out bits), name).Number;
        }
        // Sets a video option; writes the file only when the value changes, and returns whether it did. The schema's ranges are wide (ApexPhysx
        // takes any 31-bit number), so the range check only guards the bit field: the caller passes a value the game knows.
        public static bool Set(string profile, string gameParams, string name, int value)
        {
            byte[] data; Bits bits;
            Value v = Option(Load(profile, gameParams, out data, out bits), name);
            if (value < v.Min || value > v.Max) throw new ArgumentOutOfRangeException("value", "Option " + name + " takes " + v.Min + " to " + v.Max + ".");
            if (v.Number == value) return false;
            bool signed = Signed(data);
            bits.Write(v.Pos, v.Bits, (ulong)(uint)(value - v.Min));
            if (signed) BitConverter.GetBytes(Hash(data)).CopyTo(data, data.Length - 8);
            File.WriteAllBytes(profile, data);
            return true;
        }
        // The file ends with a 4-byte hash of everything before it, then the hash's length (4). The game reports the save as damaged and waits
        // for the player to accept when the hash does not match, so an edit has to renew it. The hash is h = h * 33 + byte from 5381, bytes signed.
        static uint Hash(byte[] data)
        {
            uint h = 5381;
            for (int i = 0; i < data.Length - 8; i++) h = unchecked(h * 33 + (uint)(int)(sbyte)data[i]);
            return h;
        }
        static bool Signed(byte[] data)
        {
            return BitConverter.ToInt32(data, data.Length - 4) == 4 && BitConverter.ToUInt32(data, data.Length - 8) == Hash(data);
        }
    }
}
