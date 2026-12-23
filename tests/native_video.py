"""Windows-only native harness, also used to generate the simulated preview."""
import ctypes
import functools
import re
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig, XENOS_INIT_FLAGS


class Snapshot(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in
                ("enable", "control", "base", "pitch", "offset_x", "offset_y",
                 "start_x", "start_y", "width", "height")]


class Config(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in ("base", "width", "height", "pitch", "bytes")]


def snapshot(width=640, height=480, pitch=640):
    return Snapshot(1, 2, 0x1e000000, pitch, 0, 0, 0, 0, width, height)


class CrashFrame(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in
                ("vector", "pir", "srr0_high", "srr0", "srr1_high", "srr1",
                 "dar_high", "dar", "dsisr", "lr", "ctr", "r1", "r3", "r4", "r0",
                 "nesting", "last_vector")]


class PadState(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in
                ("connected", "buttons", "lt", "rt", "lx", "ly", "rx", "ry")]


class FatEntry(ctypes.Structure):
    _fields_ = [("name", ctypes.c_char * 64), ("directory", ctypes.c_uint32),
                ("size", ctypes.c_uint32), ("cluster", ctypes.c_uint32),
                ("attributes", ctypes.c_uint32)]


class Picture(ctypes.Structure):
    """struct xo_image of include/image.h."""
    _fields_ = [("fs", ctypes.c_void_p), ("cluster", ctypes.c_uint32), ("size", ctypes.c_uint32),
                ("width", ctypes.c_uint32), ("height", ctypes.c_uint32), ("bits", ctypes.c_uint32),
                ("top_down", ctypes.c_uint32), ("data_offset", ctypes.c_uint32),
                ("stride", ctypes.c_uint32), ("colors", ctypes.c_uint32),
                ("palette", ctypes.c_uint32 * 256)]


PROGRESS_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32)
class NetCommand(ctypes.Structure):
    """struct xo_net_command of include/net.h."""
    _fields_ = [("length", ctypes.c_uint32), ("text", ctypes.c_ubyte * 128),
                ("sender_mac", ctypes.c_ubyte * 6), ("sender_address", ctypes.c_uint32),
                ("sender_port", ctypes.c_uint32)]


class WifiLink(ctypes.Structure):
    pass


class Wpa(ctypes.Structure):
    _fields_ = [("pmk", ctypes.c_ubyte * 32), ("ptk", ctypes.c_ubyte * 48), ("anonce", ctypes.c_ubyte * 32),
                ("snonce", ctypes.c_ubyte * 32), ("access_point", ctypes.c_ubyte * 6),
                ("station", ctypes.c_ubyte * 6), ("replay", ctypes.c_ubyte * 8), ("offer", ctypes.c_ubyte * 22),
                ("group_key", ctypes.c_ubyte * 32), ("group_key_bytes", ctypes.c_uint32),
                ("group_key_index", ctypes.c_uint32), ("have_ptk", ctypes.c_uint32), ("done", ctypes.c_uint32)]


class WifiNetwork(ctypes.Structure):
    _fields_ = [("channel", ctypes.c_uint32), ("signal", ctypes.c_uint32), ("security", ctypes.c_uint32),
                ("name_bytes", ctypes.c_uint32), ("name", ctypes.c_ubyte * 32), ("joinable", ctypes.c_uint32)]


class WifiJoin(ctypes.Structure):
    _fields_ = [("outcome", ctypes.c_uint32), ("code", ctypes.c_uint32), ("answered", ctypes.c_uint32),
                ("status", ctypes.c_uint32), ("capability", ctypes.c_uint32), ("identifier", ctypes.c_uint32),
                ("events", ctypes.c_uint32), ("event", ctypes.c_uint32 * 8), ("frames", ctypes.c_uint32),
                ("frame_bytes", ctypes.c_uint32), ("ethertype", ctypes.c_uint32), ("eapol", ctypes.c_uint32),
                ("eapol_type", ctypes.c_uint32), ("key_info", ctypes.c_uint32),
                ("key_data_bytes", ctypes.c_uint32), ("left", ctypes.c_uint32), ("left_result", ctypes.c_uint32)]


class WifiScan(ctypes.Structure):
    _fields_ = [("outcome", ctypes.c_uint32), ("stage", ctypes.c_uint32), ("code", ctypes.c_uint32),
                ("info", ctypes.c_uint32), ("hardware", ctypes.c_uint32), ("version", ctypes.c_uint32),
                ("region", ctypes.c_uint32), ("antennas", ctypes.c_uint32), ("release", ctypes.c_uint32),
                ("capabilities", ctypes.c_uint32), ("filter_result", ctypes.c_uint32),
                ("commands", ctypes.c_uint32), ("answer_bytes", ctypes.c_uint32), ("seen", ctypes.c_uint32),
                ("count", ctypes.c_uint32), ("network", WifiNetwork * 32)]


class WifiMessage(ctypes.Structure):
    _fields_ = [("sent", ctypes.c_uint32), ("bytes", ctypes.c_uint32), ("data", ctypes.c_ubyte * 64)]


class WifiProbe(ctypes.Structure):
    _fields_ = [("outcome", ctypes.c_uint32), ("code", ctypes.c_uint32), ("state", ctypes.c_uint32),
                ("controller", ctypes.c_uint32), ("port", ctypes.c_uint32), ("started", ctypes.c_uint32),
                ("initialised", ctypes.c_uint32), ("init_result", ctypes.c_uint32),
                ("messages", ctypes.c_uint32), ("message", WifiMessage * 14)]


class Command(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_uint32), ("buttons", ctypes.c_uint32), ("milliseconds", ctypes.c_uint32),
                ("id", ctypes.c_uint32)]


WRITE_SECTOR_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
SECTOR_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)


class MenuInfo(ctypes.Structure):
    _fields_ = [("selftest_error", ctypes.c_uint32), ("msr", ctypes.c_uint32),
                ("pir", ctypes.c_uint32), ("video", Config)]


BACKGROUND, CRASH_BACKGROUND = 0x28181000, 0x10105000
PALETTE = (0xffffff00, 0xe5c94b00, 0x80d98000, 0x5050ff00, 0x40b0ff00, 0xb0a09000)
WHITE, TITLE, GREEN, RED, AMBER, GREY = range(6)
EXPORTS = {
    "xo_video_validate": (ctypes.c_uint32, [ctypes.POINTER(Snapshot), ctypes.POINTER(Config)]),
    "xo_video_offset": (ctypes.c_uint32, [ctypes.c_uint32] * 3),
    "xo_video_check": (ctypes.c_uint32, [ctypes.POINTER(Config), ctypes.c_uint32]),
    "xo_console_init": (ctypes.c_uint32, [ctypes.POINTER(Config), ctypes.POINTER(ctypes.c_uint32),
                                          ctypes.c_uint32, ctypes.c_uint32]),
    "xo_console_cols": (ctypes.c_uint32, []),
    "xo_console_rows": (ctypes.c_uint32, []),
    "xo_console_color": (None, [ctypes.c_uint32]),
    "xo_console_putc": (None, [ctypes.c_char]),
    "xo_console_puts": (None, [ctypes.c_char_p]),
    "xo_console_hex": (None, [ctypes.c_uint32]),
    "xo_console_dec": (None, [ctypes.c_uint32]),
    "xo_console_status": (None, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_console_peek": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_console_keep": (None, [ctypes.c_void_p]),
    "xo_console_bring": (None, [ctypes.c_void_p]),
    "xo_console_take_dirty": (ctypes.c_uint32, []),
    "xo_screen_boot": (None, [ctypes.c_uint32, ctypes.POINTER(Config), ctypes.c_uint32, ctypes.c_uint32]),
    "xo_screen_status": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_screen_pad_buttons": (None, [ctypes.c_uint32]),
    "xo_pad_decode": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_usb_poll_pad": (ctypes.c_uint32, []),
    "xo_usb_pad": (ctypes.c_void_p, []),
    "xo_usb_pad_led": (None, []),
    "xo_console_home": (None, []),
    "xo_console_clear_below": (None, []),
    "xo_menu_start": (None, [ctypes.c_void_p]),
    "xo_menu_input": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_menu_deaf": (None, [ctypes.c_uint32]),                          # V1.23.9.
    "xo_menu_screen": (ctypes.c_uint32, []),
    "xo_menu_files": (None, []),
    "xo_menu_selection": (ctypes.c_uint32, []),
    "xo_smc_power_off": (ctypes.c_uint32, []),
    "xo_smc_set_led": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_smc_set_power_led": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_led_choice": (ctypes.c_uint32, []),
    "xo_smc_sensors": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32)]),
    "xo_usb_storage_generation": (ctypes.c_uint32, []),
    "xo_usb_storage_blocks": (ctypes.c_uint32, []),
    "xo_usb_storage_read": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_fat_mount": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_fat_list": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
                                      ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_fat_read": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                      ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_files_open": (None, []),
    "xo_files_input": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_files_open_nas": (None, []),                              # V1.39.0 (tests/test_v1390.py).
    "xo_files_search_text": (ctypes.c_char_p, []),
    "xo_files_search": (None, [ctypes.c_char_p]),
    "xo_disk_set_nas": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    # V1.40.0: a DVD's films (kernel/vob.c, tests/test_v1400.py).
    "xo_vob_name": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_vob_dvd_folder": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_vob_gather": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_vob_main": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_vob_read": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                      ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_vob_pack": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_test_fat_bytes": (ctypes.c_uint32, []),
    "xo_console_goto": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_app_load": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_app_find": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_void_p]),
    "xo_app_folder": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]),            # V1.22.0.
    "xo_place": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),   # V1.86.0.
    "xo_sign_check": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p]),  # V1.87.0.
    "xo_sha512_start": (None, [ctypes.c_void_p]),
    "xo_sha512_add": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_sha512_finish": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_update_test_key": (None, [ctypes.c_char_p]),
    "xo_update_test_memory": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_update_begin": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_update_part": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_update_check": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_update_install": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_update_forget": (None, []),
    "xo_disk_key_folder": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_disk_key_replace": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32,
                                              ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_place_new": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_app_locate": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_app_icon": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_app_is_program": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_files_selected": (ctypes.c_void_p, []),
    "xo_files_directory": (ctypes.c_uint32, []),
    "xo_files_resume": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_disk_volume": (ctypes.c_void_p, [ctypes.c_void_p]),
    "xo_test_app_window": (ctypes.c_void_p, []),
    "xo_test_flush_calls": (ctypes.c_uint32, []),
    "xo_console_hold": (None, [ctypes.c_uint32]),
    "xo_canvas_begin": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.POINTER(Config), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_backdrop_prepare": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_backdrop_rows": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_backdrop_lights": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_shell_face": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_shell_panel": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),               # V1.18.0.
    "xo_shell_reset": (None, []),
    "xo_canvas_clip": (None, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int]),
    "xo_canvas_unclip": (None, [ctypes.c_void_p]),
    "xo_font_small": (None, []),                    # Data: its address only (test_interface).
    "xo_files_open_program": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_paint_round": (None, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                              ctypes.c_uint32, ctypes.c_uint32]),
    "xo_paint_frame": (None, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                              ctypes.c_int, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_paint_fill": (None, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_paint_blend": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_paint_blend_layer": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_paint_float": (ctypes.c_uint32, [ctypes.c_int32, ctypes.c_uint32]),
    # V1.24.0: the film's picture for the chip (kernel/film.c).
    "xo_film_fit": (None, [ctypes.c_uint32] * 4 + [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_film_corners": (None, [ctypes.c_void_p] + [ctypes.c_uint32] * 5),
    "xo_film_place": (None, [ctypes.c_uint32] * 8 + [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_film_card_point": (ctypes.c_uint32, [ctypes.c_uint32] * 4),
    "xo_film_block": (ctypes.c_uint32, [ctypes.c_uint32] * 3 + [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_film_dot": (None, [ctypes.c_uint32] * 3 + [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_film_card": (None, [ctypes.c_void_p] + [ctypes.c_uint32] * 3),
    "xo_film_bar": (None, [ctypes.c_void_p] + [ctypes.c_uint32] * 5),
    # V1.26.0: the games (kernel/games.c, tests/test_v1260.py).
    # V1.49.0: the chip for programs, what a program gives it checked (kernel/chip_check.c).
    "xo_chip_shader_layout": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32,
                                               ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_chip_microcode": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_chip_list": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_chip_vertices": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_games_kind": (ctypes.c_void_p, [ctypes.c_char_p]),
    "xo_games_is_game": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p]),
    "xo_games_is_zip": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_games_title": (None, [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_games_sort": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_games_plain": (None, [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_games_consoles": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_games_list": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_cards_index": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_cards_text": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_cards_match": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_games_wrap": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_zip_find": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_zip_extract": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_crc32": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_app_folder_in": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_canvas_layer": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_canvas_clear_rows": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_xe_scene_picture": (ctypes.c_uint32, [ctypes.c_uint32] * 5),
    "xo_xe_scene_blend_over": (ctypes.c_uint32, []),
    "xo_disk_copy_many": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                            ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_files_copy_list": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_files_copy_destination": (ctypes.c_char_p, []),
    "xo_files_after_copy_many": (None, [ctypes.c_void_p]),
    "xo_disk_new_folder": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_files_new_folder": (ctypes.c_char_p, []),
    "xo_files_after_new_folder": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_disk_disc_kind": (ctypes.c_uint32, []),
    "xo_disk_disc_sample": (ctypes.c_void_p, []),
    "xo_paint_text": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_char_p,
                                        ctypes.c_uint32, ctypes.c_uint32]),
    "xo_paint_icon": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int, ctypes.c_int, ctypes.c_uint32,
                             ctypes.c_uint32]),
    "xo_paint_disc": (None, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_section": (ctypes.c_uint32, []),
    "xo_menu_entries": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_menu_entry_label": (ctypes.c_char_p, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_entry_picture": (ctypes.c_void_p, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),   # V1.22.0.
    "xo_menu_entry_detail": (ctypes.c_char_p, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_section_label": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_menu_set_programs": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32]),
    # V1.26.0: the section Jeux (tests/test_v1260.py).
    "xo_menu_set_games": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_set_consoles": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_menu_console": (ctypes.c_uint32, []),
    "xo_menu_game": (ctypes.c_char_p, []),
    "xo_menu_game_list": (None, [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_game_row": (ctypes.c_uint32, []),
    "xo_menu_game_list_again": (None, []),
    "xo_menu_game_card": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_game_note": (None, [ctypes.c_char_p]),
    # V1.32.0: platforms, HomeBrew, favourites, a saved state (tests/test_v1320.py).
    "xo_menu_set_console_places": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_menu_set_favorites": (None, [ctypes.c_uint32]),
    "xo_menu_game_list_marked": (None, [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                        ctypes.c_char_p]),
    "xo_menu_game_card_saved": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    # V1.50.0: a card's facts and its console; the favourites' consoles (tests/test_v1500.py).
    "xo_menu_game_card_facts": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
                                       ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_game_list_consoles": (None, [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                          ctypes.c_char_p, ctypes.c_char_p]),
    # V1.51.0: the interface's other languages (tests/test_v1510.py).
    "xo_lang_set": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    # V1.52.0: the themes (tests/test_v1520.py).
    "xo_theme_classic": (None, [ctypes.c_void_p]),
    "xo_theme_read": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_theme_use": (None, [ctypes.c_void_p]),
    "xo_theme_colour": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_theme_given": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_theme_sets": (ctypes.c_uint32, []),
    "xo_theme_value": (ctypes.c_uint32, [ctypes.c_uint32]),   # V1.53.0.
    "xo_theme_value_given": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_theme_picture": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_set_themes": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_theme": (ctypes.c_uint32, []),
    # V1.72.0: Réglages › Émulateurs.
    "xo_menu_emu": (ctypes.c_void_p, [ctypes.c_uint32]),
    "xo_menu_set_emu": (None, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_emu_count": (ctypes.c_uint32, []),
    "xo_emu_console": (ctypes.c_void_p, [ctypes.c_uint32]),
    "xo_emu_kind": (ctypes.c_void_p, [ctypes.c_uint32]),
    "xo_emu_of": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_emu_usual": (None, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_emu_plain": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_emu_changed": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_emu_pad": (None, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_emu_picture": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_emu_pack": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_emu_unpack": (None, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_emu_source_text": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_menu_set_resume": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]),   # V1.54.0.
    "xo_menu_resume_shown": (ctypes.c_uint32, []),
    "xo_boot_anim_frame": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),   # V1.55.0.
    "xo_boot_anim_farewell": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),   # V1.81.0.
    "xo_lang_set_back": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),   # V1.51.2.
    "xo_lang": (ctypes.c_void_p, [ctypes.c_char_p]),
    "xo_lang_copy": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p]),
    "xo_menu_set_languages": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_language": (ctypes.c_uint32, []),
    "xo_text_width": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p]),
    "xo_ui_assets_take": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),     # V1.85.0.
    "xo_ui_assets_taken": (ctypes.c_uint32, []),
    "xo_ui_objects_room": (None, [ctypes.c_void_p, ctypes.c_uint32]),                  # V1.86.0.
    "xo_ui_card_object": (ctypes.c_void_p, [ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_ui_tile_object": (ctypes.c_void_p, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_usb_pad_rumble": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),   # V1.85.0.
    "xo_menu_grid": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),   # V1.51.1.     # A text's width (work/coupures_langues.py).
    "xo_menu_game_fresh": (ctypes.c_uint32, []),
    "xo_favorites_read": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_favorites_write": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_games_save_name": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32]),
    # V1.27.0: a game's picture (tests/test_v1270.py).
    "xo_menu_game_picture": (None, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_game_side": (None, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    # V1.28.0: Multimédia on the hard disk and the key (tests/test_menu.py, tests/test_v1280.py).
    "xo_menu_media_kind": (ctypes.c_uint32, []),
    "xo_menu_media_choice": (None, [ctypes.c_uint32]),
    "xo_menu_media_place": (ctypes.c_uint32, []),
    # V1.30.0: Langue et région, the mouse (tests/test_v1300.py).
    "xo_menu_timezone": (ctypes.c_uint32, []),
    "xo_menu_mouse_speed": (ctypes.c_uint32, []),
    "xo_menu_mouse_left_handed": (ctypes.c_uint32, []),
    "xo_menu_set_region": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_files_media_places": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_files_open_media": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_view_picture": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_shell_picture_room": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_paint_picture": (None, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                ctypes.c_uint32]),
    "xo_games_fit": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_games_scale": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                         ctypes.c_uint32]),
    # V1.33.0: the logos (tests/test_v1330.py).
    "xo_games_scale_clear": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                               ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_set_logos": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_set_homebrew_logo": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_entry_logo": (ctypes.c_void_p, [ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32),
                                             ctypes.POINTER(ctypes.c_uint32)]),
    "xo_menu_game_folder": (ctypes.c_char_p, []),
    # V1.34.0: the search, the keyboard's screens, what is plugged in (tests/test_v1340.py).
    "xo_games_match": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p]),
    "xo_menu_set_search_room": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_search": (ctypes.c_char_p, []),
    "xo_menu_text_for": (ctypes.c_uint32, []),
    # V1.36.0: the network drive's settings (tests/test_v1360.py).
    "xo_menu_set_nas": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32,
                               ctypes.c_uint32]),                  # V1.38.0: one server at least given.
    "xo_menu_nas_slot": (ctypes.c_uint32, []),                     # V1.38.0.
    "xo_menu_nas_target": (ctypes.c_uint32, []),
    "xo_menu_answer": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_typing": (ctypes.c_uint32, []),
    "xo_menu_game_near": (ctypes.c_uint32, [ctypes.c_int]),
    "xo_usb_mouse_there": (ctypes.c_uint32, []),
    "xo_usb_pads": (ctypes.c_uint32, []),
    "xo_menu_page_count": (ctypes.c_uint32, []),
    "xo_menu_page_row": (ctypes.c_uint32, []),
    "xo_menu_page_heading": (ctypes.c_char_p, []),
    "xo_menu_page_label": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_menu_page_detail": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_menu_page_logo": (ctypes.c_void_p, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_menu_page_picture": (ctypes.c_void_p, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_cards_image": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_program": (ctypes.c_char_p, []),
    "xo_menu_set_settings": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    # M125: drawing in bands, the pages described, their words in French, the version.
    "xo_paint_list_start": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_paint_list_stop": (None, [ctypes.c_void_p]),
    "xo_canvas_band": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_paint_replay": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_paint_list_wipe": (None, [ctypes.c_void_p]),
    "xo_shell_note": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_shell_moving": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_shell_settle": (None, [ctypes.c_uint32]),                       # V1.63.0.
    "xo_shell_pointer": (None, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]),      # V1.63.1.
    "xo_shell_apart": (None, [ctypes.c_uint32]),                                    # V1.66.0.
    "xo_shell_apart_card": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_int)] * 5),
    # V1.75.0: the layout "arc" by the chip.
    "xo_shell_arc": (None, [ctypes.c_uint32]),
    "xo_shell_arc_place": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_int] + [ctypes.POINTER(ctypes.c_int)] * 3
                           + [ctypes.POINTER(ctypes.c_uint32)] * 2),
    "xo_shell_arc_disc": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_shell_arc_light": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    # V1.76.0: the arc's cards are pictures (kernel/art.c), kept in memory lent to the interface; the games played last.
    "xo_art_draw": (None, [ctypes.c_void_p] + [ctypes.c_uint32] * 7),
    "xo_shell_art_room": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_shell_art_ahead": (ctypes.c_uint32, []),
    "xo_shell_art_made": (ctypes.c_uint32, []),
    "xo_menu_set_recent": (None, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_menu_recents": (ctypes.c_uint32, []),
    "xo_menu_recent_label": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_menu_recent_console": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_menu_recent_chosen": (ctypes.c_uint32, []),
    # V1.77.0: what was played last of every kind, how far a film was left; a file opened by its folders; the tabs.
    "xo_menu_set_recent_more": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_recent_kind": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_menu_recent_part": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_recents_read": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_recents_write": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_recents_note": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_film_part": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_files_path": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_files_open_file": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p]),
    "xo_files_direct": (ctypes.c_uint32, []),
    "xo_shell_launch_from": (None, [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_int),
                                    ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_shell_launching": (None, [ctypes.c_char_p, ctypes.c_char_p]),
    # V1.78.0: the interface's sounds, the weather's words, the new settings.
    "xo_chime_play": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_chime_block": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_chime_busy": (ctypes.c_uint32, []),
    "xo_chime_length": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_weather_request": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int, ctypes.c_int]),
    "xo_weather_place_request": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p]),
    "xo_weather_read": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_weather_place_read": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_weather_sky": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_weather_fahrenheit": (ctypes.c_int, [ctypes.c_int]),
    "xo_menu_set_sounds": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_sounds": (ctypes.c_uint32, []),
    "xo_menu_boot_sound": (ctypes.c_uint32, []),
    "xo_menu_bare_bar": (ctypes.c_uint32, []),
    "xo_menu_set_system_files": (None, [ctypes.c_uint32]),                             # V1.86.0.
    "xo_menu_system_files": (ctypes.c_uint32, []),
    "xo_menu_set_weather": (None, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_menu_fahrenheit": (ctypes.c_uint32, []),
    "xo_menu_pressed": (ctypes.c_uint32, []),
    "xo_menu_disc": (ctypes.c_uint32, [ctypes.c_uint32]),                                          # V1.79.0.
    "xo_menu_ask_resume": (None, []),                                                             # V1.83.0.
    "xo_menu_resume_answered": (ctypes.c_uint32, []),
    "xo_games_disc_number": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_disc_titles": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p]),                  # V1.80.0.
    "xo_menu_set_cd_titles": (None, [ctypes.c_uint32]),
    "xo_menu_cd_titles": (ctypes.c_uint32, []),
    "xo_menu_game_tile": (None, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_menu_game_page": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_cdinfo_disc": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_cdinfo_request": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p]),
    "xo_cdinfo_read": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_cdinfo_wav_head": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p]),
    "xo_disk_track_read_with": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_disk_track_names": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_disk_album": (None, [ctypes.c_char_p]),                                        # V1.82.0.
    "xo_disk_album_folder": (ctypes.c_char_p, []),
    "xo_disk_title_name": (None, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_disk_copy_heads": (None, [ctypes.c_void_p]),
    "xo_disk_playstation": (ctypes.c_uint32, []),
    "xo_disk_image": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_disk_image_read": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_files_disc_game": (ctypes.c_uint32, []),
    "xo_files_names_changed": (ctypes.c_uint32, []),
    "xo_games_cover": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_disk_track_size": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_disk_track_read": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_dvd_peek": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_dvd_peek_sense": (ctypes.c_uint32, []),                   # V1.82.2.
    "xo_dvd_quiz": (ctypes.c_uint32, [ctypes.c_void_p]),          # V1.82.3.
    "xo_dvd_whole_begin": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),  # V1.82.4.
    "xo_dvd_whole_step": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_dvd_whole_settle": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_disk_ahead_start": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_disk_ahead_turn": (None, [ctypes.c_uint32]),
    "xo_disk_ahead_stop": (None, []),
    "xo_disk_ahead_counts": (None, [ctypes.c_void_p]),
    "xo_cdinfo_status": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_shell_chosen": (None, [ctypes.c_void_p]),
    "xo_paint_frost": (ctypes.c_uint32, [ctypes.c_uint32]),      # V1.69.0.
    "xo_paint_replay_timed": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),    # V1.70.2.
    "xo_shell_page_rest": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32)]),    # V1.67.0.
    "xo_paint_list_crosses": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_int]),
    "xo_shell_goodbye": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_shell_accent": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_shell_page_layout": (ctypes.c_uint32, []),
    "xo_menu_set_look": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_accent": (ctypes.c_uint32, []),
    "xo_menu_rest": (ctypes.c_uint32, []),
    "xo_menu_rest_minutes": (ctypes.c_uint32, []),
    "xo_menu_hold": (None, [ctypes.c_void_p]),
    "xo_french_line": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_french_known": (ctypes.c_uint32, []),
    "xo_console_generation": (ctypes.c_uint32, []),
    "xo_view_begin": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p]),
    "xo_view_place": (None, [ctypes.c_char_p]),
    "xo_view_row": (None, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_view_scroll": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_view_line": (None, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_view_gauge": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_view_key": (None, [ctypes.c_uint32, ctypes.c_char_p]),
    "xo_view_empty": (None, [ctypes.c_char_p]),
    "xo_view_keys_text": (None, [ctypes.c_char_p]),
    "xo_view_now": (ctypes.c_void_p, []),
    "xo_view_drop": (None, []),
    "xo_files_open_hard_folder": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_keyboard_look": (None, [ctypes.c_void_p]),
    "xo_smp_worked": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_heap_take_above": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_xe_scene_blend": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_xe_scene_show_into": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_menu_set_key": (None, [ctypes.c_uint32]),
    "xo_menu_entry_ready": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_backdrop": (ctypes.c_uint32, []),
    "xo_menu_motion": (ctypes.c_uint32, []),
    "xo_boot_screen": (ctypes.c_uint32, [ctypes.POINTER(Config), ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32,
                                         ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p]),
    "xo_video_cell": (None, [ctypes.POINTER(Config), ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32, ctypes.c_uint32,
                             ctypes.c_uint32, ctypes.c_char, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_gfx_begin": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_gfx_stop": (None, []),
    "xo_gfx_active": (ctypes.c_uint32, []),
    "xo_gfx_clear": (None, [ctypes.c_uint32]),
    "xo_gfx_fill": (None, [ctypes.c_uint32] * 5),
    "xo_gfx_blit": (None, [ctypes.c_uint32] * 4 + [ctypes.c_void_p]),
    "xo_gfx_text": (None, [ctypes.c_uint32] * 5 + [ctypes.c_char_p]),
    "xo_gfx_dirty": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_sound_start": (ctypes.c_uint32, []),
    "xo_sound_note": (ctypes.c_uint32, [ctypes.c_uint32] * 3),
    "xo_sound_stop": (None, []),
    "xo_sound_busy": (ctypes.c_uint32, []),
    "xo_sound_pump": (None, []),
    "xo_sound_position": (ctypes.c_uint32, []),
    "xo_test_sound_buffer": (ctypes.c_void_p, []),
    "xo_test_sound_table": (ctypes.c_void_p, []),
    "xo_image_is_bmp": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_image_open": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_image_row": (ctypes.c_uint32, [ctypes.c_void_p] + [ctypes.c_uint32] * 4 + [ctypes.c_void_p]),
    "xo_image_load": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_image_show": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_files_after_picture": (None, [ctypes.c_uint32]),
    "xo_files_after_home": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_files_after_note": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_files_after_folders": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_files_after_copy": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_files_after_delete": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_files_after_move": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_files_target": (ctypes.c_char_p, []),
    "xo_files_destination": (ctypes.c_char_p, []),
    "xo_files_copy_folder": (ctypes.c_char_p, []),
    "xo_disk_delete": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_disk_move": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_disk_rename": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_files_new_name": (ctypes.c_char_p, []),
    "xo_files_after_rename": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_files_named": (None, [ctypes.c_uint32]),
    "xo_disk_delete_tree": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32),
                                              ctypes.POINTER(ctypes.c_uint32)]),
    "xo_disk_survey": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32),
                                         ctypes.POINTER(ctypes.c_uint32)]),
    "xo_files_erase_total": (ctypes.c_uint32, []),
    "xo_xenos_trial": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_leftover_read": (None, [ctypes.c_void_p]),
    "xo_ata_prepare": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_leftover_as_xell": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_smc_bridge": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_void_p]),
    "xo_smc_bridge_gate": (None, [ctypes.c_uint32]),
    "xo_smc_sound_on": (ctypes.c_uint32, []),
    "xo_hdmi_sound_trial": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_files_after_delete_all": (None, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_disk_home_folders": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_dvd_read_many": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_iso_fast": (None, [ctypes.c_void_p]),
    "xo_disk_measure": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                          ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_files_after_measure": (None, [ctypes.c_void_p]),
    "xo_disk_disc_speed": (ctypes.c_uint32, []),
    "xo_dvd_set_speed": (ctypes.c_uint32, []),
    "xo_dvd_waits": (None, [ctypes.c_void_p]),
    "xo_dvd_on_idle": (None, [ctypes.c_void_p]),
    "xo_dvd_changes": (ctypes.c_uint32, []),
    "xo_disk_tray": (None, [ctypes.c_uint32]),
    "xo_disk_changed": (ctypes.c_uint32, []),
    "xo_files_watch": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_net_set_wired": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_net_arp_ask": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                         ctypes.c_uint32]),
    "xo_net_arp_answer": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                            ctypes.c_void_p, ctypes.c_void_p]),
    "xo_net_udp": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                     ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32,
                                     ctypes.c_char_p, ctypes.c_uint32]),
    "xo_net_udp_for": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                         ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_dns_allowed": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_dns_query": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p]),
    "xo_dns_answer": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p,
                                        ctypes.c_void_p]),
    "xo_dns_public": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_inet_open": (None, [ctypes.c_void_p]),
    "xo_inet_close": (None, [ctypes.c_void_p]),
    "xo_inet_lookup": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32,
                                         ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                         ctypes.c_uint32, ctypes.c_uint32]),
    "xo_inet_step": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                       ctypes.c_void_p, ctypes.c_uint32]),
    "xo_inet_fetch": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32,
                                        ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p,
                                        ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                        ctypes.c_uint32]),
    # V1.29.0: the time asked by the way out (tests/test_v1290.py).
    "xo_inet_time": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32,
                                       ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                       ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_net_tcp": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                     ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32,
                                     ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                     ctypes.c_char_p, ctypes.c_uint32]),
    "xo_net_tcp_for": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                         ctypes.c_void_p]),
    "xo_tcp_start": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                            ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                            ctypes.c_uint32]),
    "xo_tcp_step": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                      ctypes.c_void_p, ctypes.c_uint32]),
    "xo_tcp_forget": (None, [ctypes.c_void_p]),
    "xo_http_allowed": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p]),
    "xo_http_request": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p]),
    "xo_http_read": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_wifi_on_frame": (None, [ctypes.c_void_p]),
    "xo_wifi_send": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_wifi_mac": (ctypes.c_void_p, []),
    "xo_wifi_losses": (ctypes.c_uint32, []),
    "xo_wifi_retry_wait": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_menu_ask_internet": (None, []),
    "xo_net_wired": (ctypes.c_uint32, []),
    "xo_dhcp_start": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_dhcp_stop": (None, [ctypes.c_void_p]),
    "xo_dhcp_renew": (None, [ctypes.c_void_p]),
    "xo_dhcp_bound": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_dhcp_step": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p,
                                       ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_dhcp_renews_in": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_wifi_lease": (None, [ctypes.c_uint32]),
    "xo_wifi_renew": (None, []),
    "xo_wifi_dhcp": (ctypes.c_void_p, []),
    "xo_wifi_group_renewals": (ctypes.c_uint32, []),
    "xo_dvd_read_audio_many": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_disk_copy_target": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_disk_copy_size": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_disk_copy_track": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p,
                                             ctypes.c_void_p, ctypes.c_void_p]),
    "xo_disk_copy_run": (ctypes.c_uint32, []),
    "xo_wpa_group_keep": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_wpa_group_input": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p,
                                             ctypes.c_void_p]),
    "xo_wpa_group_forget": (None, [ctypes.c_void_p]),
    "xo_disk_copy": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p,
                                       ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_disk_copy_name": (None, [ctypes.c_char_p, ctypes.c_char_p]),
    "xo_disk_copy_folder": (ctypes.c_char_p, [ctypes.c_char_p]),
    "xo_disk_copy_allowed": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_fat_file_sector": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_fat_forget": (None, [ctypes.c_void_p]),
    "xo_save_name": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_void_p]),
    "xo_save_read": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_void_p,
                                       ctypes.c_uint32, ctypes.c_void_p]),
    "xo_save_write": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_void_p,
                                        ctypes.c_uint32, ctypes.c_void_p]),
    "xo_usb_storage_write": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_usb_storage_write_many": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_disk_write_many": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_disk_write": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_enet_start": (ctypes.c_uint32, []),
    "xo_enet_started": (ctypes.c_uint32, []),
    "xo_enet_mac": (ctypes.c_void_p, []),
    "xo_enet_mac_is_real": (ctypes.c_uint32, []),
    "xo_enet_found": (ctypes.c_uint32, []),
    "xo_enet_link": (ctypes.c_uint32, []),
    "xo_enet_send": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_enet_receive": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_net_configure": (None, [ctypes.c_char_p]),
    "xo_net_input": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                       ctypes.c_void_p]),
    "xo_net_broadcast": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p,
                                           ctypes.c_uint32]),
    "xo_netlog_reset": (None, []),
    "xo_netlog_char": (None, [ctypes.c_char]),
    "xo_netlog_line": (None, [ctypes.c_char_p]),
    "xo_netlog_take": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_netlog_dropped": (ctypes.c_uint32, []),
    "xo_command_parse": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_command_allowed": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_netlog_usb_line": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                             ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_console_tap": (None, [ctypes.c_void_p]),
    "xo_test_enet_memory": (ctypes.c_void_p, []),
    "xo_usb_descriptors": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p,
                                             ctypes.c_void_p]),
    "xo_wifi_probe": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_wifi_report": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_wpa_start": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                            ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p]),
    "xo_wpa_input": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p,
                                       ctypes.c_void_p]),
    "xo_wpa_pairwise_key": (ctypes.c_void_p, [ctypes.c_void_p]),
    "xo_wpa_forget": (None, [ctypes.c_void_p]),
    "xo_keyboard_open": (None, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_keyboard_input": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_keyboard_text": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_keyboard_length": (ctypes.c_uint32, []),
    "xo_keyboard_close": (None, []),
    "xo_keyboard_preset": (None, [ctypes.c_char_p]),
    "xo_menu_private": (ctypes.c_uint32, []),
    "xo_sha1_start": (None, [ctypes.c_void_p]),
    "xo_sha1_add": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_sha1_finish": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_hmac_sha1": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p,
                            ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_pbkdf2_sha1": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                              ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_wpa_prf": (None, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32,
                          ctypes.c_void_p, ctypes.c_uint32]),
    "xo_aes128_key": (None, [ctypes.c_void_p, ctypes.c_char_p]),
    "xo_aes128_encrypt": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_void_p]),
    "xo_aes128_decrypt": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_void_p]),
    "xo_aes_wrap": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_aes_unwrap": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_crypto_selftest": (ctypes.c_uint32, []),
    "xo_wifi_scan": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_wifi_scan_page": (ctypes.c_uint32, []),
    "xo_wifi_listed": (ctypes.c_uint32, []),
    "xo_wifi_list_draw": (None, [ctypes.c_uint32]),
    "xo_wifi_forget": (None, []),
    "xo_wifi_join": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_wifi_join_page": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_wifi_connect": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_wifi_connect_page": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_wifi_online": (ctypes.c_uint32, []),
    "xo_wifi_kept": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_wifi_connect_key": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_void_p]),
    "xo_wifi_auto": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_wifi_on_mark": (None, [ctypes.c_void_p]),   # V1.56.1.
    "xo_wifi_prefer": (None, [ctypes.c_char_p, ctypes.c_uint32]),   # V1.59.0, V1.60.0.
    "xo_wifi_auto_point": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_wifistore_count": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_wifistore_find": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                            ctypes.c_void_p]),
    "xo_wifistore_put": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                           ctypes.c_char_p]),
    "xo_wifistore_clear": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_smp_start": (None, []),
    "xo_smp_entry": (None, [ctypes.c_uint32]),
    "xo_smp_step": (None, [ctypes.c_uint32]),
    "xo_smp_busy": (ctypes.c_uint32, []),
    "xo_spread_fill": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_spread_copy": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_spread_limit": (None, [ctypes.c_uint32]),
    "xo_spread_last": (ctypes.c_uint32, []),
    "xo_app_tasks": (ctypes.c_uint32, [ctypes.c_uint32] * 1),
    "xo_app_needs": (ctypes.c_uint32, [ctypes.c_uint32] * 1),         # V1.20.0.
    "xo_team_claim": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_team_claimed": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_app_base": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_test_app_second": (ctypes.c_void_p, []),
    "xo_test_vm_program": (ctypes.POINTER(ctypes.c_uint32), []),
    "xo_team_reset": (None, [ctypes.c_uint32] * 1),
    "xo_team_main": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_team_add": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_team_remove": (None, [ctypes.c_uint32] * 1),
    "xo_team_is_ready": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_team_size": (ctypes.c_uint32, [ctypes.c_uint32] * 1),
    "xo_team_thread": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_team_leave": (None, [ctypes.c_uint32] * 2),
    "xo_team_fault": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_team_running": (ctypes.c_uint32, [ctypes.c_uint32] * 1),
    "xo_team_may": (ctypes.c_uint32, [ctypes.c_uint32] * 3),
    "xo_team_start": (ctypes.c_uint32, [ctypes.c_uint32] * 4),
    "xo_team_state": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_team_collect": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_team_ready": (None, [ctypes.c_uint32] * 2),
    "xo_team_next": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_team_work": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_team_end": (None, [ctypes.c_uint32] * 4),
    "xo_spread_wide": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_spread_wide_now": (ctypes.c_uint32, []),
    "xo_words_copy": (None, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_words_fill": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_words_not": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_wide_check": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_spread_vector_now": (ctypes.c_uint32, []),
    "xo_irq_device_serve": (None, [ctypes.c_uint32] * 3),
    "xo_irq_device_serving": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_irq_devices_served": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_device_count": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_enet_irq": (None, [ctypes.c_uint32]),
    "xo_enet_irq_ack": (ctypes.c_uint32, []),
    "xo_usb_irq": (None, [ctypes.c_uint32] * 2),
    "xo_usb_irq_ack": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_usb_running": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_ehci_irq": (None, [ctypes.c_uint32]),
    "xo_ehci_irq_ack": (ctypes.c_uint32, []),
    "xo_gpu_blank_irq": (None, [ctypes.c_uint32]),
    "xo_gpu_blank_ack": (None, []),
    "xo_gpu_blank_status": (ctypes.c_uint32, []),
    "xo_edid_read": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_xenos_edid": (ctypes.c_void_p, [ctypes.c_void_p]),
    "xo_xenos_survey": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_xenos_hd": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_xenos_edid_again": (None, [ctypes.c_uint32]),   # V1.57.0.
    "xo_xenos_edid_given_again": (ctypes.c_uint32, []),
    "xo_xenos_edid_cost": (None, [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),   # V1.62.0.
    "xo_hdmi_sound_blind": (ctypes.c_uint32, []),
    "xo_hdmi_screen_probe": (ctypes.c_uint32, []),
    "xo_smc_ask_waited": (ctypes.c_uint32, []),
    "xo_smc_ask_spread": (None, [ctypes.POINTER(ctypes.c_uint32)]),     # V1.62.1.
    "xo_smc_send_waited": (ctypes.c_uint32, []),                        # V1.63.1.
    "xo_test_eighths": (ctypes.c_uint32, []),
    "xo_survey_sum": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_survey_take": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_leftover_read": (None, [ctypes.c_void_p]),
    "xo_menu_set_devices": (None, [ctypes.c_uint32] * 2),
    "xo_menu_devices_wanted": (ctypes.c_uint32, []),
    "xo_menu_hd_page": (None, []),
    "xo_smp_rest_main_until": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_test_vmx_blocks": (ctypes.c_uint32, []),
    "xo_test_vmx_wrong": (ctypes.c_uint32, []),
    "xo_wide_better": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_test_wide_reset": (None, []),
    "xo_test_wide_blocks": (ctypes.c_uint32, []),
    "xo_test_wide_wrong": (ctypes.c_uint32, []),
    "xo_test_wide_fault": (None, [ctypes.c_uint32]),
    "xo_video_printable": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_ask": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_smp_asked": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_smp_answer": (None, [ctypes.c_uint32] * 2),
    "xo_smp_ask_stop": (None, [ctypes.c_uint32] * 2),
    "xo_smp_ask_hook": (None, [ctypes.c_void_p]),
    "xo_smp_jobs": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_last_ms": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_run": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_smp_run_on": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_smp_wait": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32]),
    "xo_wifi_key_thread": (ctypes.c_uint32, []),
    "xo_wifi_key_ms": (ctypes.c_uint32, []),
    "xo_smp_arrive": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_alive": (ctypes.c_uint32, []),
    "xo_smp_beats": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_work": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_post": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_smp_done": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_smp_hold": (None, [ctypes.c_uint32, ctypes.c_uint32]),          # V1.23.8.
    "xo_smp_gone": (None, [ctypes.c_uint32]),                           # V1.45.0 (tests/test_v1450.py).
    "xo_ehci_flawed": (ctypes.c_uint32, []),
    "xo_ehci_cut": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_ehci_stopped": (ctypes.c_uint32, []),                           # V1.46.0 (tests/test_v1460.py).
    "xo_wpa_start_key": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p,
                                ctypes.c_char_p, ctypes.c_char_p]),
    "xo_wifi_service": (None, [ctypes.c_void_p]),
    "xo_wifi_log": (None, []),
    "xo_wifi_watch": (None, []),
    "xo_wifi_counters": (None, [ctypes.c_void_p]),
    "xo_wifi_took": (ctypes.c_uint32, []),                           # V1.43.0 (tests/test_v1430.py).
    "xo_usb_wifi_room": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_wifi_broken": (ctypes.c_uint32, []),
    "xo_net_health": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_net_tcp_option": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                            ctypes.c_void_p]),     # V1.44.0 (tests/test_v1440.py).
    "xo_wifi_disconnect": (None, []),
    "xo_netlog_peek": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_menu_list_row": (ctypes.c_uint32, []),
    "xo_usb_wifi_open": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_usb_wifi_send": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_usb_wifi_receive": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_usb_wifi_data_send": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_usb_wifi_data_receive": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_usb_wifi_data_poll": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_net_direct": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]),
    "xo_net_is_local": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_net_answer": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_void_p, ctypes.c_uint32]),
    "xo_dhcp_build": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_dhcp_parse": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_void_p]),
    "xo_netlog_listener": (None, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_netlog_direct": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_test_pool": (ctypes.c_void_p, []),
    "xo_test_sync_calls": (ctypes.c_uint32, []),
    "xo_test_set_sync_hook": (None, [ctypes.c_void_p]),              # V1.42.1 (tests/test_v1421.py).
    "xo_test_set_low": (None, [ctypes.c_void_p]),
    "xo_screen_crash": (ctypes.c_uint32, [ctypes.POINTER(CrashFrame), ctypes.POINTER(Config),
                                          ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32]),
    "xo_usb_probe": (ctypes.c_uint32, []),
    "xo_usb_start": (ctypes.c_uint32, []),
    "xo_usb_poll": (None, []),
    "xo_test_set_hooks": (None, [ctypes.c_void_p] * 3),
    "xo_test_set_hooks8": (None, [ctypes.c_void_p] * 2),
    "xo_console_place": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32)] * 3),
    "xo_keymap": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_keyboard_type": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_cda_volume": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_usb_poll_keyboard": (None, []),
    "xo_usb_key_take": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_usb_keyboard": (ctypes.c_uint32, []),
    "xo_dvd_toc": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_dvd_read_audio": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_hdd_probe": (ctypes.c_uint32, []),
    "xo_hdd_read": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_hdd_write": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_hdd_write_gate": (None, [ctypes.c_uint32]),
    "xo_hdd_written": (ctypes.c_uint32, []),
    "xo_hdd_waits": (None, [ctypes.c_void_p]),
    "xo_hdd_read_many": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_hdd_write_many": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_disk_make_home": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_disk_make_note": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                            ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_disk_make_folders": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32),
                                               ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_hdd_report": (ctypes.c_void_p, []),
    "xo_fatx_mount": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_fatx_clusters": (ctypes.c_uint32, []),
    "xo_fatx_found": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_fatx_runs": (None, [ctypes.c_void_p]),              # V1.23.5: a file's sectors by runs.
    "xo_fatx_forget": (None, []),
    "xo_cda_start": (None, [ctypes.c_void_p]),
    "xo_cda_feed": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p]),
    "xo_cda_granule": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_sound_room": (ctypes.c_uint32, []),
    "xo_sound_pcm": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_disk_source": (ctypes.c_uint32, []),
    "xo_disk_audio": (ctypes.c_uint32, []),
    "xo_files_open_hard": (None, []),
    "xo_gfx_touch_all": (None, []),
    "xo_smp_rest_set": (None, [ctypes.c_uint32]),
    "xo_smp_rest_on": (ctypes.c_uint32, []),
    "xo_smp_rest_main": (None, []),
    "xo_dvd_probe": (ctypes.c_uint32, []),
    "xo_dvd_read": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_dvd_report": (ctypes.c_void_p, []),
    "xo_iso_mount": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_iso_sectors": (ctypes.c_uint32, []),
    "xo_iso_wide": (ctypes.c_uint32, []),
    "xo_udf_mount": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_udf_fast": (None, [ctypes.c_void_p]),
    "xo_udf_report": (ctypes.c_void_p, []),
    "xo_udf_place": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_disk_udf": (ctypes.c_uint32, []),
    "xo_hfs_mount": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_hfs_fast": (None, [ctypes.c_void_p]),
    "xo_hfs_report": (ctypes.c_void_p, []),
    "xo_hfs_place": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_disk_hfs": (ctypes.c_uint32, []),
    "xo_usb_poll_more": (ctypes.c_uint32, []),
    "xo_usb_player": (ctypes.c_void_p, [ctypes.c_uint32]),
    "xo_usb_mouse_take": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_usb_hub_ports": (ctypes.c_uint32, []),
    "xo_shell_hit": (ctypes.c_uint32, [ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_menu_set_resolution": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_menu_resolution_choice": (ctypes.c_uint32, []),
    "xo_menu_resolution_page": (None, []),
    "xo_disk_disc_problem": (ctypes.c_uint32, []),
    "xo_disk_select": (None, [ctypes.c_uint32]),
    "xo_disk_current": (ctypes.c_void_p, [ctypes.c_void_p]),                 # V1.17.1.
    "xo_disk_mounts": (ctypes.c_uint32, []),
    "xo_disk_hard_document": (ctypes.c_void_p, [ctypes.c_void_p]),
    "xo_disk_hard_forget": (None, []),
    "xo_disk_on_disc": (ctypes.c_uint32, []),
    "xo_files_open_disc": (None, []),
    "xo_keymap_select": (None, [ctypes.c_uint32]),
    "xo_keymap_selected": (ctypes.c_uint32, []),
    "xo_keymap_name": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_keymap_compose": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_keymap_type": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32,
                                         ctypes.POINTER(ctypes.c_uint32)]),
    "xo_key_repeat": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_usb_key_held": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32)]),
    "xo_keyboard_accents": (None, [ctypes.c_uint32]),
    "xo_picture_is": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_picture_decode": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                            ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32),
                                            ctypes.POINTER(ctypes.c_uint32)]),
    "xo_picture_fit": (None, [ctypes.c_uint32] * 4 + [ctypes.POINTER(ctypes.c_uint32)] * 2),
    "xo_picture_show": (ctypes.c_uint32, [ctypes.c_void_p] + [ctypes.c_uint32] * 4),
    "xo_wav_is": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_wav_open": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_wav_restart": (None, [ctypes.c_void_p]),
    "xo_wav_convert": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32,
                                         ctypes.POINTER(ctypes.c_uint32), ctypes.c_void_p, ctypes.c_uint32]),
    "xo_usb_storage_read_many": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_fat_fast": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_smc_cable": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32)]),
    "xo_smc_clock": (ctypes.c_uint32, [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_date_from_seconds": (None, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_smc_poll": (ctypes.c_uint32, []),
    "xo_smc_event": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_smc_events_lost": (ctypes.c_uint32, []),
    "xo_hardware_read": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_hardware_cpu": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_hardware_board": (ctypes.c_char_p, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_hardware_cable": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_hardware_hdmi": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_hardware_device": (ctypes.c_char_p, [ctypes.c_uint32]),
    "xo_ramtest": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_gpu_screen": (None, [ctypes.c_void_p]),
    "xo_gpu_in_blank": (ctypes.c_uint32, []),
    "xo_gpu_show": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_gpu_wait_blank": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_gpu_count_start": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_gpu_count_sample": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_gpu_count_rate": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_gpu_count_blank_share": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_xe_start": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_xe_trip": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_xe_on": (ctypes.c_uint32, []),
    "xo_xe_settings": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_xe_settled": (ctypes.c_uint32, []),
    "xo_xe_edram": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]),
    "xo_xe_edram_ready": (ctypes.c_uint32, []),
    "xo_xe_edram_budget": (None, [ctypes.c_uint32]),
    "xo_xe_forget": (None, []),
    "xo_xe_clear": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p,
                                      ctypes.c_uint32, ctypes.c_void_p]),
    "xo_xe_triangle": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_xe_cleared": (ctypes.c_uint32, []),
    "xo_xe_drawn": (ctypes.c_uint32, []),
    "xo_xe_cube_poses": (ctypes.c_uint32, []),
    "xo_xe_cube": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                     ctypes.c_void_p]),
    "xo_xe_turned": (ctypes.c_uint32, []),
    "xo_xe_scene_start": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p,
                                            ctypes.c_uint32, ctypes.c_void_p]),
    "xo_xe_scene_mesh": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_xe_scene_draw": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]),
    "xo_xe_scene_show": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_xe_scene_end": (None, []),
    "xo_xe_scene_on": (ctypes.c_uint32, []),
    "xo_xe_draw_forget": (None, []),
    "xo_vm_entry": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_vm_user_entry": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_vm_user_map": (ctypes.c_uint32, [ctypes.c_uint32] * 5),
    "xo_vm_user_unmap": (ctypes.c_uint32, [ctypes.c_uint32] * 3),
    "xo_vm_user_clear": (None, [ctypes.c_uint32] * 1),
    "xo_user_memory": (ctypes.c_uint32, [ctypes.c_uint32] * 4),
    "xo_user_text": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_user_check": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p]),
    "xo_user_result": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_user_can_lend": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_user_lend": (ctypes.c_uint32, [ctypes.c_uint32] * 3),
    "xo_user_take_back": (ctypes.c_uint32, [ctypes.c_uint32] * 2),
    "xo_user_reset": (None, [ctypes.c_uint32] * 1),
    "xo_user_is_save": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_user_is_kernel_save": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_vm_kernel_table": (None, [ctypes.c_uint32]),
    "xo_vm_user_table": (None, [ctypes.c_uint32] * 2),
    "xo_test_vm_tables": (ctypes.POINTER(ctypes.c_uint32), []),
    "xo_test_vm_user_pages": (ctypes.POINTER(ctypes.c_uint32), []),
    "xo_vm_walk": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_test_vm_table": (ctypes.POINTER(ctypes.c_uint32), []),
    "xo_zones_reset": (None, []),
    "xo_zones_declare": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p]),
    "xo_zones_count": (ctypes.c_uint32, []),
    "xo_zones_at": (ctypes.c_void_p, [ctypes.c_uint32]),
    "xo_zones_unclaimed": (ctypes.c_uint32, []),
    "xo_zones_inside": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_heap_reset": (None, []),
    "xo_heap_open": (None, [ctypes.c_uint32]),
    "xo_heap_is_open": (ctypes.c_uint32, []),
    "xo_heap_take": (ctypes.c_void_p, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_heap_give": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_heap_give_all": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_heap_size": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_heap_owner": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_heap_span_taken": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_heap_state": (None, [ctypes.c_void_p]),
    "xo_irq_reload": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_taken": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_irq_ticks": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_stopped": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_reset": (None, []),
    "xo_irq_signal_arm": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_irq_signal_armed": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_external": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_irq_signals": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_signal_none": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_signal_at": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_clock_arm": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_irq_clock_armed": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_clocks": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_clock_first": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_clock_at": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_smc_arm": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_irq_smc_armed": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_smcs": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_smc_serve": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_irq_smc_serving": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_hdd_arm": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_irq_hdd_armed": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_hdds": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_hdd_serve": (None, [ctypes.c_uint32, ctypes.c_uint32]),
    "xo_irq_hdd_serving": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_signal_odd": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
    "xo_smp_sleep_set": (None, [ctypes.c_uint32, ctypes.c_void_p]),
    "xo_smp_sleep_on": (ctypes.c_uint32, []),
    "xo_smp_asleep": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_wakes": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_watch": (ctypes.c_uint32, []),
    "xo_smp_lost": (ctypes.c_uint32, []),
    "xo_smp_test_clock": (None, [ctypes.c_uint32]),
    "xo_smp_test_awake": (None, []),
    "xo_irq_woken": (None, [ctypes.c_uint32] * 3),
    "xo_irq_wakes": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_wake_last": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_wake_first": (ctypes.c_uint32, [ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]),
    "xo_irq_user": (None, [ctypes.c_uint32] * 3),
    "xo_irq_user_ticks": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_user_left": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_user_at": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_irq_user_reset": (None, [ctypes.c_uint32] * 1),
    "xo_irq_rate": (None, [ctypes.c_uint32]),
    "xo_irq_hz": (ctypes.c_uint32, []),
    "xo_irq_may_pause": (ctypes.c_uint32, [ctypes.c_uint32]),
    "xo_smp_guard_set": (None, [ctypes.c_void_p]),
    "xo_usb_storage_fast": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_usb_wifi_is_fast": (ctypes.c_uint32, []),                       # V1.41.0 (tests/test_v1410.py).
    "xo_usb_wifi_take_stats": (None, [ctypes.c_void_p]),                 # V1.41.1 (tests/test_v1411.py).
    "xo_usb_storage_shares": (ctypes.c_uint32, []),
    "xo_usb_storage_is_fast": (ctypes.c_uint32, []),
    "xo_ehci_on": (ctypes.c_uint32, []),
    "xo_ehci_stop": (None, []),
    "xo_inflate": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                     ctypes.POINTER(ctypes.c_uint32)]),
    "xo_png_is": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_png_decode": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                        ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32),
                                        ctypes.POINTER(ctypes.c_uint32)]),
    "xo_jpeg_is": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32]),
    "xo_jpeg_decode": (ctypes.c_uint32, [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                         ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32)]),
}
# V1.33.0: variables read or set from the tests (ctypes.c_uint32.in_dll).
DATA_EXPORTS = ("xo_png_transparency", "xo_lang_missed", "xo_ui_card_words")
READ_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)
DELAY_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32)
_library = None


class OfProgram:
    """The library as the code of one program meets it (docs/PROTECTION.md,
    step 7): the functions that take the program are given this one, so that
    the same tests run for each of them."""

    def __init__(self, lib, program):
        self._lib, self._program = lib, program

    def __getattr__(self, name):
        function = getattr(self._lib, name)
        if name == "xo_app_load":
            return lambda fs, file, entry: function(fs, file, self._program, entry)
        if name == "xo_vm_user_table":
            return lambda thread: function(thread, self._program)
        takes = (name.startswith(("xo_team_", "xo_vm_user_", "xo_smp_ask", "xo_smp_answer"))
                 or name in ("xo_user_memory", "xo_user_text", "xo_user_check", "xo_user_can_lend", "xo_user_lend",
                             "xo_user_take_back", "xo_user_reset", "xo_app_tasks"))
        if not takes or name in ("xo_team_claimed", "xo_smp_ask_hook"): return function
        return functools.partial(function, self._program)


# The public number shown on the screen (include/version.h, since V1.0.0).
VERSION = re.search(r'#define XO_VERSION "([^"]+)"', (ROOT / "include/version.h").read_text(encoding="utf-8")).group(1)

RENDERER_SOURCES = ("chip_check", "film", "games", "vob", "video", "console", "screen", "usb", "pad", "menu", "smc", "fat", "disk", "files", "app", "gfx", "sound", "image", "save", "enet", "net", "dns", "inet", "tcp", "http", "sock", "netlog", "wifi", "wifiscan", "crypto", "keyboard", "wpa", "wifistore", "smp", "spread", "words", "dvd", "iso", "udf", "hfs", "hdd", "fatx", "fatx_write", "fat_write", "cdaudio", "keymap", "png", "jpeg", "picture", "wav", "hardware", "irq", "ehci", "zones", "gpu", "xe", "xe_ucode", "xe_edram", "xe_draw", "xenos_init", "leftover", "atainit", "vm", "user", "team", "logo", "bootanim", "logo_data", "ui_assets", "ui_file", "digest", "hidpad", "sign", "update", "paint", "art", "chime", "weather", "cdinfo", "shell", "french", "view", "lang", "theme", "edid",
                 "../tests/host_usb_shim")
_variants = 0


def load_variant(path, old, new):
    """The same library with one rule taken out of one kernel file (M105):
    that file compiled again, every other object of load_renderer kept."""
    global _variants
    load_renderer()
    zig, out = find_zig(), ROOT / "build/host-tests"
    name = Path(path).stem
    text = (ROOT / path).read_text(encoding="utf-8")
    assert text.count(old) == 1, old
    _variants += 1
    source = out / ("variant%d-%s.c" % (_variants, name))
    source.write_text(text.replace(old, new), encoding="utf-8", newline="\n")
    changed = source.with_suffix(".obj")
    subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                    "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-Wno-unused-variable", "-Wno-unused-parameter", "-Wno-unused-but-set-variable",
                    *(XENOS_INIT_FLAGS if name == "xenos_init" else []),
                    *(["-DXO_UPDATE_TEST_KEY"] if name == "update" else []),      # V1.87.0: the tests' own key.
                    "-I", str(ROOT / "include"), "-c", str(source), "-o", str(changed)], check=True)
    objects = [str(changed) if Path(other).name == name else str(out / (Path(other).name + ".obj"))
               for other in RENDERER_SOURCES]
    dll = out / ("variant%d.dll" % _variants)
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                    "/out:" + str(dll), *("/export:" + export for export in EXPORTS),
                    *("/export:%s,DATA" % export for export in DATA_EXPORTS), *objects], check=True)
    lib = ctypes.CDLL(str(dll))
    for export, (restype, argtypes) in EXPORTS.items():
        getattr(lib, export).restype = restype
        getattr(lib, export).argtypes = argtypes
    take_interface(lib)
    return lib


_interface_files = []


def take_interface(lib):
    """V1.85.0: APP\\INTERFACE.DAT given to the library, as the kernel takes it from the key (kernel/ui_file.c);
    kept alive with the library, 4-byte aligned."""
    data = (ROOT / "interface/INTERFACE.DAT").read_bytes()
    buffer = (ctypes.c_uint32 * ((len(data) + 3) // 4))()
    ctypes.memmove(buffer, data, len(data))
    _interface_files.append(buffer)
    assert lib.xo_ui_assets_take(ctypes.addressof(buffer), len(data)) == 1
    # V1.86.0: the cards' real objects in the theme's colour, in memory the kernel gives (kernel/main.c).
    words = ctypes.c_uint32.in_dll(lib, "xo_ui_card_words").value
    room = (ctypes.c_uint32 * words)()
    _interface_files.append(room)
    lib.xo_ui_objects_room(ctypes.addressof(room), words)


def load_renderer():
    """Compile the real video, console and screen code for Windows x64."""
    global _library
    if _library is not None:
        return _library
    zig = find_zig()
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    objects = []
    for name in RENDERER_SOURCES:
        obj = out / (Path(name).name + ".obj")
        subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                        "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11",
                        "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "include"),
                        *(["-fwrapv"] if name == "xe_edram" else []),      # As the kernel's build does.
                        *(["-fwrapv", "-fno-strict-aliasing", "-DXO_XE_CUBE"] if name == "xe_draw" else []),
                        *(XENOS_INIT_FLAGS if name == "xenos_init" else []),       # As the kernel's build does (M111).
                        *(["-DXO_UPDATE_TEST_KEY"] if name == "update" else []),  # V1.87.0: the tests' own key.
                        "-c", str(ROOT / "kernel" / (name + ".c")), "-o", str(obj)], check=True)
        objects.append(str(obj))
    dll = out / "display.dll"
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                    "/out:" + str(dll), *("/export:" + name for name in EXPORTS),
                    *("/export:%s,DATA" % name for name in DATA_EXPORTS), *objects],
                   check=True)
    lib = ctypes.CDLL(str(dll))
    for name, (restype, argtypes) in EXPORTS.items():
        getattr(lib, name).restype = restype
        getattr(lib, name).argtypes = argtypes
    take_interface(lib)
    _library = lib
    return lib


def untile(config, buf):
    """Rows of raw pixel words in screen order, via the independent formula."""
    return [[buf[reference_index(x, y, config.pitch)] for x in range(config.width)]
            for y in range(config.height)]


def menu_goto(press, lines, text, down=0x0002, rb=0x0200, right=0x0008):
    """M124: from the main menu, the cursor on the entry `text`: RB from
    section to section, then RIGHT from card to card (V1.51.1: DOWN goes to
    the row of cards below), DOWN from row to row in a sub-menu. `lines` gives the text screen's
    non-empty rows (the title, the section's line, its entries, the hint)."""
    def find(entries, step):
        for i, row in enumerate(entries):
            if row[2:] == text or row[2:].startswith(text + " : "):     # A setting shows its value.
                cursor = next(k for k, e in enumerate(entries) if e.startswith("> "))
                for _ in range((i - cursor) % len(entries)):
                    press(step)
                return True
        return False

    for _ in range(3):                          # V1.28.0: from a sub-menu of Réglages, back to the sections.
        if any(r.startswith("LB RB : SECTIONS") for r in lines()):
            break
        press(0x2000)
    for _ in range(7):                          # V1.26.0: eight sections; V1.28.0: seven (Réseau in Réglages).
        rows = lines()
        hint = next(i for i, r in enumerate(rows) if r.startswith("LB RB : SECTIONS"))
        entries = rows[2:hint]
        if find(entries, right):
            return
        if rows[1].startswith("REGLAGES"):      # V1.28.0: its sub-menus, each opened and looked into.
            for k, row in enumerate(entries):
                if row[2:] not in GROUPS:
                    continue
                cursor = next(i for i, e in enumerate(lines()[2:]) if e.startswith("> "))
                for _ in range((k - cursor) % len(entries)):
                    press(right)
                press(0x1000)                   # A: the sub-menu.
                if find([r for r in lines() if r.startswith(("> ", "  "))], down):
                    return
                press(0x2000)                   # B: back to Réglages, on the same card.
        press(rb)
    raise AssertionError("no entry %r in the main menu" % text)


# V1.28.0: Réglages' sub-menus (kernel/menu.c, groups).
GROUPS = ("RESEAU", "AFFICHAGE", "PERSONNALISATION", "SON", "LANGUE ET REGION", "MANETTE, CLAVIER ET SOURIS")


def screen_text(lib):
    """Console contents as text lines; the status row is the last one."""
    rows, cols = lib.xo_console_rows(), lib.xo_console_cols()
    return ["".join(chr(lib.xo_console_peek(r, c) & 255) for c in range(cols)).rstrip()
            for r in range(rows + 1)]


def reference_index(x, y, pitch):
    # Independent bit-position formulation of the documented tile layout.
    local = ((x & 3) | ((y & 1) << 2) | ((x & 4) << 1)
             | ((x & 8) << 1) | (((x >> 4) ^ (y >> 3)) & 1) << 5
             | ((y & 2) << 5) | ((y & 4) << 5) | ((y & 8) << 5) | ((y & 16) << 5))
    return ((y // 32) * (pitch // 32) + x // 32) * 1024 + local


WifiLink._fields_ = [("outcome", ctypes.c_uint32), ("code", ctypes.c_uint32), ("join", WifiJoin),
                     ("first", ctypes.c_uint32), ("second", ctypes.c_uint32), ("third", ctypes.c_uint32),
                     ("fourth", ctypes.c_uint32), ("keys", ctypes.c_uint32),
                     ("pairwise_result", ctypes.c_uint32), ("group_result", ctypes.c_uint32),
                     ("frames_after", ctypes.c_uint32), ("dhcp", ctypes.c_uint32),
                     ("address", ctypes.c_uint32), ("mask", ctypes.c_uint32), ("router", ctypes.c_uint32),
                     ("lease_seconds", ctypes.c_uint32), ("arps", ctypes.c_uint32), ("pings", ctypes.c_uint32),
                     ("kept", ctypes.c_uint32)]
