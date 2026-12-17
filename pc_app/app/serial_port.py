"""The serial port, through Windows. It listens; to the board it can write only the few commands for
the files of its card (COMMAND), and none of them reaches the car."""
import ctypes
import re
import time
from ctypes import wintypes

from i18n import tr


COMMAND = re.compile(rb"(?:LIST [0-9A-F]{2}|(?:READ|DONE) [0-9A-F]{2} (?:LOG|SHOT)/[A-Za-z0-9_.-]{1,60} \d{1,10}|STOP)\n\Z")


class PortLost(Exception):
    """The port does not exist (any more)."""


class PortBusy(Exception):
    """Another program has it open."""


class DCB(ctypes.Structure):
    _fields_ = [("DCBlength", wintypes.DWORD), ("BaudRate", wintypes.DWORD),
                ("flags", wintypes.DWORD), ("wReserved", wintypes.WORD),
                ("XonLim", wintypes.WORD), ("XoffLim", wintypes.WORD),
                ("ByteSize", ctypes.c_ubyte), ("Parity", ctypes.c_ubyte),
                ("StopBits", ctypes.c_ubyte), ("XonChar", ctypes.c_ubyte),
                ("XoffChar", ctypes.c_ubyte), ("ErrorChar", ctypes.c_ubyte),
                ("EofChar", ctypes.c_ubyte), ("EvtChar", ctypes.c_ubyte),
                ("wReserved1", wintypes.WORD)]


class COMMTIMEOUTS(ctypes.Structure):
    _fields_ = [(n, wintypes.DWORD) for n in (
        "ReadIntervalTimeout", "ReadTotalTimeoutMultiplier", "ReadTotalTimeoutConstant",
        "WriteTotalTimeoutMultiplier", "WriteTotalTimeoutConstant")]


class COMSTAT(ctypes.Structure):
    _fields_ = [("bits", wintypes.DWORD), ("cbInQue", wintypes.DWORD), ("cbOutQue", wintypes.DWORD)]


def prepare_dcb(dcb):
    """115200 8N1, no flow control, DTR and RTS off.

    flags: bit 0 fBinary; 4-5 fDtrControl; 12-13 fRtsControl; 0 = DISABLE.
    On the ESP32-S3 (USB Serial/JTAG) RTS=1 with DTR=0 means reset, so neither of the
    lines is ever turned on. The speed does not matter over USB CDC.
    """
    dcb.DCBlength = ctypes.sizeof(DCB)
    dcb.BaudRate, dcb.ByteSize, dcb.Parity, dcb.StopBits = 115200, 8, 0, 0
    dcb.flags = 0x0001
    dcb.XonChar, dcb.XoffChar = 0x11, 0x13   # SetCommState refuses equal values
    return dcb


class WindowsPort:
    """Direct access to the port through kernel32."""

    def __init__(self, name):
        k = self.k = ctypes.WinDLL("kernel32", use_last_error=True)
        k.CreateFileW.restype = wintypes.HANDLE
        k.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                                  wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        k.ReadFile.argtypes = [wintypes.HANDLE, wintypes.LPVOID, wintypes.DWORD,
                               ctypes.POINTER(wintypes.DWORD), wintypes.LPVOID]
        k.WriteFile.argtypes = [wintypes.HANDLE, wintypes.LPCVOID, wintypes.DWORD,
                                ctypes.POINTER(wintypes.DWORD), wintypes.LPVOID]
        for f, kind in (("GetCommState", DCB), ("SetCommState", DCB), ("SetCommTimeouts", COMMTIMEOUTS)):
            getattr(k, f).argtypes = [wintypes.HANDLE, ctypes.POINTER(kind)]
        k.SetupComm.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD]
        k.ClearCommError.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD), ctypes.POINTER(COMSTAT)]
        k.CloseHandle.argtypes = [wintypes.HANDLE]
        self.name = name
        self.h = k.CreateFileW("\\\\.\\" + name, 0xC0000000, 0, None, 3, 0, None)
        if self.h in (None, wintypes.HANDLE(-1).value):
            self.h = None
            code = ctypes.get_last_error()
            if code in (5, 32):
                raise PortBusy(name)
            raise PortLost(tr("{port} does not exist", port=name) if code == 2 else tr("{step}: Windows error {code}", step="CreateFile", code=code))
        try:
            dcb = DCB()
            dcb.DCBlength = ctypes.sizeof(DCB)
            self._need(k.GetCommState(self.h, ctypes.byref(dcb)), "GetCommState")
            self._need(k.SetCommState(self.h, ctypes.byref(prepare_dcb(dcb))), "SetCommState")
            # Returns as soon as there is data; otherwise after at most 100 ms.
            ct = COMMTIMEOUTS(0xFFFFFFFF, 0xFFFFFFFF, 100, 0, 100)
            self._need(k.SetCommTimeouts(self.h, ctypes.byref(ct)), "SetCommTimeouts")
            k.SetupComm(self.h, 1 << 20, 4096)   # only a request; the driver may refuse
        except PortLost:
            self.close()
            raise
        self.buf = ctypes.create_string_buffer(65536)
        self.silent_since = None

    def _need(self, ok, step):
        if not ok:
            raise PortLost(tr("{step}: Windows error {code}", step=step, code=ctypes.get_last_error()))

    def read(self):
        n = wintypes.DWORD()
        self._need(self.k.ReadFile(self.h, self.buf, len(self.buf), ctypes.byref(n), None), "ReadFile")
        if n.value:
            self.silent_since = None
            return self.buf.raw[:n.value]
        # Zero bytes = silence, not a disconnection. Every second the driver is asked.
        now = time.monotonic()
        if self.silent_since is None:
            self.silent_since = now
        elif now - self.silent_since > 1:
            self.silent_since = now
            errors, status = wintypes.DWORD(), COMSTAT()
            self._need(self.k.ClearCommError(self.h, ctypes.byref(errors), ctypes.byref(status)), "ClearCommError")
            if self.name.upper() not in list_ports():
                raise PortLost(tr("the port disappeared"))
        return b""

    def write(self, command):
        """One of the commands of COMMAND, nothing else. The board that does not take it in 100 ms does not get it."""
        if not COMMAND.match(command):
            raise ValueError("not a command for the board: %r" % command)
        n = wintypes.DWORD()
        self._need(self.k.WriteFile(self.h, command, len(command), ctypes.byref(n), None), "WriteFile")

    def close(self):
        if self.h:
            self.k.CloseHandle(self.h)
            self.h = None


def list_ports():
    """The existing ports, from the registry. None is opened."""
    import winreg
    r = []
    try:
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DEVICEMAP\SERIALCOMM") as k:
            i = 0
            while True:
                try:
                    r.append(str(winreg.EnumValue(k, i)[1]).upper())
                except OSError:
                    break
                i += 1
    except OSError:
        pass
    return sorted(r)


class SimulatedPort:
    """Replays a file in pieces, as if it came from the board."""

    def __init__(self, path, pause=0.02, piece=997):
        self.f, self.pause, self.piece = open(path, "rb"), pause, piece

    def read(self):
        time.sleep(self.pause)
        return self.f.read(self.piece)

    def close(self):
        self.f.close()
