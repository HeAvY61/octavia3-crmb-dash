"""The board over Wi-Fi, for recorder.py: the same records as on the cable (docs/FORMAT_EN.md)."""
import http.client
import time

import board_find
from board_api import BoardError
from i18n import tr
from serial_port import PortLost, WindowsPort, list_ports

NAME = "WIFI"


class NetworkPort:
    """read() gives what came; the board sends a STAT every second, so silence means a broken link."""
    CHECK_S = 1.0

    def __init__(self):
        self._need_live()
        if not board_find.load()["key"]:
            raise PortLost(tr("no cable; for Wi-Fi, pair the board in the tab Board"))
        try:
            self.board = board_find.find()
            self.answer = self.board.live()
        except BoardError as e:
            raise PortLost(tr("no cable; on Wi-Fi: {why}", why=e)) from None
        self.checked_at = time.monotonic()

    def _need_live(self):
        if not board_find.load()["live"]:
            raise PortLost(tr("no cable; live over Wi-Fi is turned off in the page"))

    def read(self):
        now = time.monotonic()
        if now - self.checked_at >= self.CHECK_S:
            self.checked_at = now
            self._need_live()
        try:
            data = self.answer.read1(65536)
        except (OSError, http.client.HTTPException, ValueError) as e:
            raise PortLost(tr("the Wi-Fi link broke ({why})", why=type(e).__name__)) from None
        if not data:
            raise PortLost(tr("the board ended the live values"))
        return data

    def close(self):
        self.answer.close()
        self.answer.connection.close()


def open_any(cable):
    """The cable when it is there, otherwise Wi-Fi."""
    return WindowsPort(cable) if cable in list_ports() else NetworkPort()
