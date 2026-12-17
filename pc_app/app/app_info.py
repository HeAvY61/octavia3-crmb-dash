"""Version and folders of the PC application, in one place."""
import os

VERSION = "3.4"                 # independent of the board's versions

APP_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT_DIR = os.path.dirname(APP_DIR)
WEB_DIR = os.path.join(APP_DIR, "web")
CAPTURES_DIR = os.path.join(ROOT_DIR, "captures")
LOGS_DIR = os.path.join(ROOT_DIR, "logs")             # copied from the card of the board
FIRMWARE_DIR = os.path.join(ROOT_DIR, "firmware")     # versions that can be sent to the board
