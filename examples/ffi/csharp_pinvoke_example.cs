// Serivexa v1.0.0 C# P/Invoke FFI 예제 (정적 분석·참고용; dotnet SDK 설치 시 실행 가능)
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class SerivexaNative
{
    private const string LibName = "serivexa_c";

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern uint svx_c_abi_version();

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern int svx_parse_json(byte[] data, UIntPtr len, IntPtr limits, out IntPtr outVal);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern ulong svx_value_hash(IntPtr val);

    [DllImport(LibName, CallingConvention = CallingConvention.Cdecl)]
    public static extern void svx_value_free(IntPtr val);

    public static void Main()
    {
        if (svx_c_abi_version() != 1) throw new InvalidOperationException("ABI mismatch");
        byte[] json = Encoding.UTF8.GetBytes("{\"sdk\":\"Serivexa\",\"ver\":1}");
        int rc = svx_parse_json(json, (UIntPtr)json.Length, IntPtr.Zero, out IntPtr handle);
        if (rc != 0 || handle == IntPtr.Zero) throw new InvalidOperationException("Parse failed");
        try
        {
            ulong hash = svx_value_hash(handle);
            Console.WriteLine($"C# P/Invoke OK: hash={hash}");
        }
        finally
        {
            svx_value_free(handle);
        }
    }
}
