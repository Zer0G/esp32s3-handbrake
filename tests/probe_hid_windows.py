"""Read-only Windows probe: inspect the single-axis automobile simulation HID descriptor and report."""
import ctypes as c
from ctypes import wintypes as w
import json


class GUID(c.Structure):
    _fields_ = [("data1", w.DWORD), ("data2", w.WORD), ("data3", w.WORD),
                ("data4", w.BYTE * 8)]


class Interface(c.Structure):
    _fields_ = [("size", w.DWORD), ("guid", GUID), ("flags", w.DWORD),
                ("reserved", c.c_void_p)]


def probe():
    setup = c.WinDLL("setupapi", use_last_error=True)
    hid = c.WinDLL("hid", use_last_error=True)
    kernel = c.WinDLL("kernel32", use_last_error=True)
    guid = GUID()
    hid.HidD_GetHidGuid(c.byref(guid))
    setup.SetupDiGetClassDevsW.argtypes = [c.POINTER(GUID), w.LPCWSTR, w.HWND, w.DWORD]
    setup.SetupDiGetClassDevsW.restype = w.HANDLE
    setup.SetupDiEnumDeviceInterfaces.argtypes = [w.HANDLE, c.c_void_p, c.POINTER(GUID), w.DWORD, c.POINTER(Interface)]
    setup.SetupDiGetDeviceInterfaceDetailW.argtypes = [w.HANDLE, c.POINTER(Interface), c.c_void_p, w.DWORD, c.POINTER(w.DWORD), c.c_void_p]
    setup.SetupDiDestroyDeviceInfoList.argtypes = [w.HANDLE]
    kernel.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, c.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
    kernel.CreateFileW.restype = w.HANDLE
    kernel.CloseHandle.argtypes = [w.HANDLE]
    hid.HidD_GetPreparsedData.argtypes = [w.HANDLE, c.POINTER(c.c_void_p)]
    hid.HidP_GetCaps.argtypes = [c.c_void_p, c.c_void_p]
    hid.HidD_FreePreparsedData.argtypes = [c.c_void_p]
    hid.HidD_GetInputReport.argtypes = [w.HANDLE, c.c_void_p, w.ULONG]
    devices = setup.SetupDiGetClassDevsW(c.byref(guid), None, None, 0x12)
    try:
        index = 0
        while True:
            interface = Interface(size=c.sizeof(Interface))
            if not setup.SetupDiEnumDeviceInterfaces(devices, None, c.byref(guid), index, c.byref(interface)):
                break
            index += 1
            required = w.DWORD()
            setup.SetupDiGetDeviceInterfaceDetailW(devices, c.byref(interface), None, 0, c.byref(required), None)
            detail = c.create_string_buffer(required.value)
            w.DWORD.from_buffer(detail).value = 8 if c.sizeof(c.c_void_p) == 8 else 6
            if not setup.SetupDiGetDeviceInterfaceDetailW(devices, c.byref(interface), detail,
                                                          required, c.byref(required), None):
                raise c.WinError(c.get_last_error())
            path = c.wstring_at(c.addressof(detail) + 4)
            if "vid_303a&pid_4002" not in path.lower():
                continue
            handle = kernel.CreateFileW(path, 0x80000000, 3, None, 3, 0, None)
            if handle == c.c_void_p(-1).value:
                raise c.WinError(c.get_last_error())
            try:
                data = c.c_void_p()
                if not hid.HidD_GetPreparsedData(handle, c.byref(data)):
                    raise c.WinError(c.get_last_error())
                caps = (w.WORD * 32)()
                try:
                    assert hid.HidP_GetCaps(data, caps) == 0x110000
                finally:
                    hid.HidD_FreePreparsedData(data)
                assert (caps[0], caps[1], caps[2], caps[23], caps[24]) == (2, 2, 3, 0, 1), list(caps)
                report = (w.BYTE * caps[2])()
                if not hid.HidD_GetInputReport(handle, report, len(report)):
                    raise c.WinError(c.get_last_error())
                return {"usage": "Automobile Simulation Device", "axes": caps[24], "buttons": caps[23],
                        "input_report_bytes_with_id": caps[2], "axis": report[1] | report[2] << 8}
            finally:
                kernel.CloseHandle(handle)
        raise RuntimeError("Handbrake HID not found")
    finally:
        setup.SetupDiDestroyDeviceInfoList(devices)


if __name__ == "__main__":
    print(json.dumps(probe()))
