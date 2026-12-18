//===-- CSXWriterRuntime.cpp - Emitted C# runtime helpers -----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CSXWriter.h"

using namespace llvm;

void CSXWriter::emitRuntime() {
  Out << R"CSX(
public static class __Rt
{
  public static int __LdI8(int p) => __Program.__S.Mem[p];
  public static int __LdI16(int p) => __Program.__S.Mem[p] | (__Program.__S.Mem[p + 1] << 8);
  public static bool __LdBool(int p) => __Program.__S.Mem[p] != 0;
  public static int __LdI32(int p) => BinaryPrimitives.ReadInt32LittleEndian(__Program.__S.Mem.AsSpan(p));
  public static long __LdI64(int p) => BinaryPrimitives.ReadInt64LittleEndian(__Program.__S.Mem.AsSpan(p));
  public static float __LdF32(int p) => BitConverter.Int32BitsToSingle(BinaryPrimitives.ReadInt32LittleEndian(__Program.__S.Mem.AsSpan(p)));
  public static double __LdF64(int p) => BitConverter.Int64BitsToDouble(BinaryPrimitives.ReadInt64LittleEndian(__Program.__S.Mem.AsSpan(p)));

  public static void __StI8(int p, int v) => __Program.__S.Mem[p] = (byte)v;
  public static void __StI16(int p, int v) { __Program.__S.Mem[p] = (byte)v; __Program.__S.Mem[p + 1] = (byte)(v >> 8); }
  public static void __StBool(int p, bool v) => __Program.__S.Mem[p] = (byte)(v ? 1 : 0);
  public static void __StI32(int p, int v) => BinaryPrimitives.WriteInt32LittleEndian(__Program.__S.Mem.AsSpan(p), v);
  public static void __StI64(int p, long v) => BinaryPrimitives.WriteInt64LittleEndian(__Program.__S.Mem.AsSpan(p), v);
  public static void __StF32(int p, float v) => __StI32(p, BitConverter.SingleToInt32Bits(v));
  public static void __StF64(int p, double v) => __StI64(p, BitConverter.DoubleToInt64Bits(v));

  public static void __MemCpy(int dst, int src, int n) { if (n > 0) Buffer.BlockCopy(__Program.__S.Mem, src, __Program.__S.Mem, dst, n); }
  public static void __MemMove(int dst, int src, int n) { if (n > 0) Buffer.BlockCopy(__Program.__S.Mem, src, __Program.__S.Mem, dst, n); }
  public static void __MemSet(int dst, int v, int n) { if (n > 0) __Program.__S.Mem.AsSpan(dst, n).Fill((byte)v); }
  public static int __MemCmp(int a, int b, int n)
  {
    // Word-at-a-time: the first differing byte is the lowest differing byte of
    // the XOR on a little-endian host, so one trailing-zero count locates it.
    // No SIMD here -- RyuJIT does not vectorize this, and the sandbox does not
    // expose the hardware intrinsics.
    int i = 0;
    for (; i + 8 <= n; i += 8)
    {
      ulong x = BinaryPrimitives.ReadUInt64LittleEndian(__Program.__S.Mem.AsSpan(a + i));
      ulong y = BinaryPrimitives.ReadUInt64LittleEndian(__Program.__S.Mem.AsSpan(b + i));
      ulong d = x ^ y;
      if (d != 0)
      {
        int k = BitOperations.TrailingZeroCount(d) / 8;
        int xb = __Program.__S.Mem[a + i + k], yb = __Program.__S.Mem[b + i + k];
        return xb < yb ? -1 : 1;
      }
    }
    for (; i < n; ++i)
    {
      int x = __Program.__S.Mem[a + i], y = __Program.__S.Mem[b + i];
      if (x != y) return x < y ? -1 : 1;
    }
    return 0;
  }

  public static int __Malloc(int n)
  {
    if (n <= 0) n = 0;
    int size = (n + 15) & ~15;
    if (size < 16) size = 16;
    if (__Program.__S.HeapTop + 16 + size > __Program.__S.HeapEnd) throw new OutOfMemoryException("csx heap exhausted");
    int h = __Program.__S.HeapTop;
    __Program.__S.HeapTop = h + 16 + size;
    __StI32(h, size);
    return h + 16;
  }
  public static int __Calloc(int n, int m)
  {
    long total = (long)n * (long)m;
    if (total > int.MaxValue) throw new OutOfMemoryException();
    int p = __Malloc((int)total);
    __MemSet(p, 0, (int)total);
    return p;
  }
  public static int __Realloc(int p, int n)
  {
    if (p == 0) return __Malloc(n);
    int old = __LdI32(p - 16);
    int q = __Malloc(n);
    __MemCpy(q, p, Math.Min(old, n));
    return q;
  }
  public static void __Free(int p) { }

  public static string __ReadCString(int p)
  {
    int n = 0;
    while (__Program.__S.Mem[p + n] != 0) n++;
    char[] chars = new char[n];
    for (int i = 0; i < n; ++i) chars[i] = (char)__Program.__S.Mem[p + i];
    return new string(chars);
  }
  public static void __Log(string s) => Log.Info(s);

  public static int __FpToSi32(double x)
  {
    if (double.IsNaN(x)) return 0;
    if (x >= 2147483647.0) return int.MaxValue;
    if (x <= -2147483648.0) return int.MinValue;
    return (int)x;
  }
  public static int __FpToUi32(double x)
  {
    if (double.IsNaN(x) || x <= 0.0) return 0;
    if (x >= 4294967295.0) return unchecked((int)uint.MaxValue);
    return unchecked((int)(uint)x);
  }
  public static long __FpToSi64(double x)
  {
    if (double.IsNaN(x)) return 0;
    if (x >= 9223372036854775808.0) return long.MaxValue;
    if (x <= -9223372036854775808.0) return long.MinValue;
    return (long)x;
  }
  public static long __FpToUi64(double x)
  {
    if (double.IsNaN(x) || x <= 0.0) return 0;
    if (x >= 18446744073709551616.0) return unchecked((long)ulong.MaxValue);
    return unchecked((long)(ulong)x);
  }

  public static int __FShl(int a, int b, int c) { int s = c & 31; return s == 0 ? a : unchecked((int)(((uint)a << s) | ((uint)b >> (32 - s)))); }
  public static long __FShl(long a, long b, long c) { int s = (int)(c & 63); return s == 0 ? a : unchecked((long)(((ulong)a << s) | ((ulong)b >> (64 - s)))); }
  public static int __FShr(int a, int b, int c) { int s = c & 31; return s == 0 ? b : unchecked((int)(((uint)b << (32 - s)) | ((uint)a >> s))); }
  public static long __FShr(long a, long b, long c) { int s = (int)(c & 63); return s == 0 ? b : unchecked((long)(((ulong)b << (64 - s)) | ((ulong)a >> s))); }

}
)CSX";
}
