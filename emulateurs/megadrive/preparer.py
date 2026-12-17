"""Copies the parts of Mednafen 1.32.1 and ymfm that MD.XOA builds, from sources/ (the archives, unpacked as they
came) into port/third_party/, then makes there the changes the port needs, each marked "XenonOS:" in the code.
Run again, it starts from the archives' files each time: what is in port/third_party/ is always these files and
these changes, nothing else.

    python preparer.py

Kept (each file's licence read in its header, LISEZMOI.md):
  Mednafen's Mega Drive module (src/md: Genesis Plus by Charles MacDonald, and the Mednafen Team), its 68000
  (src/hw_cpu/m68k) and its Z80 (src/hw_cpu/z80-fuse, Fuse's), src/endian.h: GPL-2.0-or-later; COPYING.
  ymfm's OPN cores (the YM2612) and what they include: BSD-3-Clause; LICENSE.
  CrabEmu's SN76489 (the PSG), from SMS.XOA's copy (work/sms): GPL-2.0.
Not kept: Mednafen's own YM2612, PSG and sound buffers (LGPL-2.1+: md/sound.cpp is replaced by port/md_sound.cpp),
the Mega-CD (md/cd), the debugger, the SVP's processor (ssp16.c, not built by Mednafen either).
Written for XenonOS, GPL-2.0.
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
MEDNAFEN = HERE / "sources" / "mednafen"
YMFM = HERE / "sources" / "ymfm-main"
CRABEMU = HERE.parent / "sms" / "port" / "third_party" / "smsplus-gx" / "source" / "sound" / "crabemu_sn76489"
OUT = HERE / "port" / "third_party"
STAGE = {}
# Mednafen's src/ becomes third_party/mednafen/mednafen/, so that its "#include <mednafen/...>" find it.
MDFN_OUT = OUT / "mednafen" / "mednafen"

MD_FILES = ["genesis.cpp", "genesis.h", "genio.cpp", "genio.h", "header.cpp", "header.h", "hvc.h", "macros.h",
            "mem68k.cpp", "mem68k.h", "membnk.cpp", "membnk.h", "memvdp.cpp", "memvdp.h", "memz80.cpp", "memz80.h",
            "shared.h", "sound.h", "system.cpp", "system.h", "vcnt.h", "vdp.cpp", "vdp.h", "vdp_run.inc", "debug.h"]
CART = ["cart.cpp", "cart.h"] + ["map_%s.%s" % (n, e) for n in ("eeprom", "ff", "realtec", "rmx3", "rom", "sbb",
                                                                "sram", "ssf2", "svp", "yase") for e in ("cpp", "h")]
INPUT = ["%s.%s" % (n, e) for n in ("4way", "gamepad", "megamouse", "multitap") for e in ("cpp", "h")]
M68K = ["m68k.cpp", "m68k.h", "m68k_instr.inc"]
Z80 = ["opcodes_base.c", "z80.cpp", "z80.h", "z80_cb.c", "z80_ddfd.c", "z80_ddfdcb.c", "z80_ed.c", "z80_macros.h",
       "z80_ops.cpp"]
YMFM_FILES = ["ymfm.h", "ymfm_opn.h", "ymfm_opn.cpp", "ymfm_fm.h", "ymfm_fm.ipp", "ymfm_adpcm.h", "ymfm_adpcm.cpp",
              "ymfm_ssg.h", "ymfm_ssg.cpp"]


def copy_all():
    """The files kept, as they came; then patch_all(). What ends the same as before keeps its date (construire.py
    then keeps its object); a file no longer kept is removed."""
    global STAGE
    plan = [(MEDNAFEN / "COPYING", OUT / "mednafen" / "COPYING"),
            (MEDNAFEN / "src" / "endian.h", MDFN_OUT / "endian.h")]
    plan += [(MEDNAFEN / "src" / "md" / f, MDFN_OUT / "md" / f) for f in MD_FILES]
    plan += [(MEDNAFEN / "src" / "md" / "cart" / f, MDFN_OUT / "md" / "cart" / f) for f in CART]
    plan += [(MEDNAFEN / "src" / "md" / "input" / f, MDFN_OUT / "md" / "input" / f) for f in INPUT]
    plan += [(MEDNAFEN / "src" / "hw_cpu" / "m68k" / f, MDFN_OUT / "hw_cpu" / "m68k" / f) for f in M68K]
    plan += [(MEDNAFEN / "src" / "hw_cpu" / "z80-fuse" / f, MDFN_OUT / "hw_cpu" / "z80-fuse" / f) for f in Z80]
    plan += [(YMFM / "LICENSE", OUT / "ymfm" / "LICENSE"), (YMFM / "README.md", OUT / "ymfm" / "README.md")]
    plan += [(YMFM / "src" / f, OUT / "ymfm" / "src" / f) for f in YMFM_FILES]
    plan += [(CRABEMU / f, OUT / "crabemu_sn76489" / f) for f in ("sn76489.c", "sn76489.h")]
    STAGE = {target.relative_to(OUT).as_posix(): source.read_bytes() for source, target in plan}
    return len(plan)


def write_out():
    changed = 0
    for relative, data in STAGE.items():
        target = OUT / relative
        if not target.is_file() or target.read_bytes() != data:
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            changed += 1
    for old in [p for p in OUT.rglob("*") if p.is_file()]:
        if old.relative_to(OUT).as_posix() not in STAGE:
            old.unlink()
    return changed


def read(relative):
    """A file to be written in third_party/ as text with "\\n" line ends, and whether it had "\\r\\n" (some of
    Mednafen's do)."""
    text = STAGE[relative].decode("latin-1")
    return text.replace("\r\n", "\n"), "\r\n" in text


def write(relative, text, crlf):
    STAGE[relative] = (text.replace("\n", "\r\n") if crlf else text).encode("latin-1")


def patch(relative, old, new, count=1):
    """Replaces `old` by `new` in one file of third_party/, `count` times exactly (or stops everything)."""
    text, crlf = read(relative)
    found = text.count(old)
    if found != count:
        sys.exit("preparer : %s : %d fois au lieu de %d : %r" % (relative, found, count, old[:80]))
    write(relative, text.replace(old, new), crlf)


def cut(relative, start, end, new, keep_end=True):
    """Replaces what lies from `start` up to `end` (kept when keep_end; "" for the file's end) by `new`; each
    found once exactly."""
    text, crlf = read(relative)
    if text.count(start) != 1 or (end and text.count(end) != 1):
        sys.exit("preparer : %s : bornes %r / %r introuvables ou doubles" % (relative, start[:60], end[:60]))
    a = text.index(start)
    b = text.index(end, a) if end else len(text)
    if end and not keep_end:
        b += len(end)
    write(relative, text[:a] + new + text[b:], crlf)


SYS = "mednafen/mednafen/md/system.cpp"
CARTF = "mednafen/mednafen/md/cart/cart.cpp"


def patch_all():
    # --- md/system.cpp: no Mega-CD, no exceptions, no settings files; the region from the file's name; the
    # functions MD.XOA calls in the place of Mednafen's module table.
    patch(SYS, '#include "cd/cd.h"\n', '/* XenonOS: no Mega-CD (md/cd is not built). */\n')
    patch(SYS, " if(MD_IsCD)\n  MDCD_Reset(poweron);\n else\n  MDCart_Reset();\n",
          " MDCart_Reset();\t/* XenonOS: no Mega-CD. */\n")
    cut(SYS, "static void CloseGame(void)\n{\n try\n", "static const struct \n",
        "static void CloseGame(void)\n{\n /* XenonOS: the cartridge's memory is kept by MD.XOA itself (game_store). */\n"
        " Cleanup();\n}\n\n")
    patch(SYS, "   game_overseas = false;\n   game_pal = true;\n  }\n \n",
          "   game_overseas = false;\n   game_pal = true;\n  }\n\n"
          "  /* XenonOS: a game whose file's name says European runs as on a European console (50 Hz), when its\n"
          "     header allows it (or says nothing), as XNES and SMS.XOA do. */\n"
          "  if(XenonOS_European && ((ginfo.region_support & REGIONMASK_OVERSEAS_PAL) || !ginfo.region_support))\n"
          "  {\n   game_overseas = true;\n   game_pal = true;\n  }\n \n")
    cut(SYS, "     MDFNGameInfo->DesiredInput.resize(8);\n", "     mtt = e.tap;\n",
        "     /* XenonOS: every virtual port has its pad (MD.XOA's pads 1 to 4 on ports 1 to 4). */\n")
    patch(SYS, "static void Load(GameFile* gf)\n{\n try\n {\n", "static void Load(GameFile* gf)\n{\n {\t/* XenonOS: no exceptions. */\n")
    cut(SYS, "  LoadCommonPost(ginfo);\n }\n catch(...)\n {\n  Cleanup();\n  throw;\n }\n}\n\nstatic void LoadCD(",
        "static void DoSimpleCommand(int cmd)\n",
        "  LoadCommonPost(ginfo);\n }\n}\n\n/* XenonOS: no Mega-CD (LoadCD, TestMagicCD). */\n\n")
    cut(SYS, "static const MDFNSetting_EnumList RegionList[] =", "",
                    "/* XenonOS: what MD.XOA calls, in the place of Mednafen's module table (EmulatedMD) and settings. */\n"
                    "void XenonOS_Load(GameFile* gf) { Load(gf); }\n"
                    "void XenonOS_Close(void) { CloseGame(); }\n"
                    "void XenonOS_Emulate(EmulateSpecStruct* espec) { Emulate(espec); }\n"
                    "void XenonOS_StateAction(StateMem* sm, const unsigned load) { StateAction(sm, load, false); }\n"
                    "void XenonOS_Command(int cmd) { DoSimpleCommand(cmd); }\n"
                    "void SetLayerEnableMask(uint64 mask) { MainVDP.SetLayerEnableMask(mask); }\n"
                    "\n}\n")

    # Measures (MD.XOA's journal, one picture in 16: XENONOS_PROF_*, shim/mednafen/mednafen.h) and the pictures not
    # shown: their lines are not drawn (XenonOS_SkipRender); the sprites are still read (parse_satb, the overflow).
    patch(SYS, "  Main68K.Step();\n", "  XENONOS_PROF_BEGIN(m68k);\t/* XenonOS: measures. */\n  Main68K.Step();\n"
          "  XENONOS_PROF_END(m68k, 0);\n")
    patch(SYS, "   int32 z80_temp = z80_do_opcode() * 15;\n",
          "   XENONOS_PROF_BEGIN(z80);\t/* XenonOS: measures. */\n   int32 z80_temp = z80_do_opcode() * 15;\n"
          "   XENONOS_PROF_END(z80, 1);\n")
    patch(SYS, "MainVDP.Run();", "{ XENONOS_PROF_BEGIN(vdp); MainVDP.Run(); XENONOS_PROF_END(vdp, 2); }\t/* XenonOS: measures. */",
          count=2)
    patch("mednafen/mednafen/md/vdp_run.inc", "        render_line(scanline);\n",
          "        if(!XenonOS_SkipRender)\t/* XenonOS: a picture not shown is not drawn; measures. */\n"
          "        {\n         XENONOS_PROF_BEGIN(lines);\n         render_line(scanline);\n"
          "         XENONOS_PROF_END(lines, 3);\n        }\n")

    # Reading a plain cartridge's ROM (the "ROM" board): straight from the ROM, without bringing the Z80 and the VDP
    # up to time first (MD_UpdateSubStuff) nor the two calls through pointers. A ROM read has no effect and depends
    # on nothing else; every access to what the Z80 or the VDP see, and the end of each instruction, still brings
    # them up to time, so they see the same. The 68000 reads its instructions there: tens of thousands a picture.
    for size, body in (("8", "  return XenonOS_FlatROM[address & 0xFFFFFF];\n"),
                       ("16", "  return READ_WORD_MSB(XenonOS_FlatROM, address & 0xFFFFFF);\n")):
        patch("mednafen/mednafen/md/mem68k.cpp",
              "static INLINE uint%s MD_ReadMemory%s(uint32 address)\n{\n MD_UpdateSubStuff();\n" % ("8" if size == "8" else "16", size),
              "static INLINE uint%s MD_ReadMemory%s(uint32 address)\n{\n"
              " /* XenonOS: a plain cartridge's ROM, read straight (preparer.py says why). */\n"
              " if(MDFN_LIKELY((address & 0xFFFFFF) < XenonOS_FlatROMSize)%s)\n%s\n"
              " MD_UpdateSubStuff();\n" % ("8" if size == "8" else "16", size, "" if size == "8" else " && !(address & 1)", body))
    patch(CARTF, "     cart_hardware = bh->MapperMake(ginfo, cart_rom, Cart_ROM_Size, bh->iparam, bh->sparam);\n",
          "     cart_hardware = bh->MapperMake(ginfo, cart_rom, Cart_ROM_Size, bh->iparam, bh->sparam);\n"
          "     /* XenonOS: a plain ROM (no bank, no memory) is read straight by mem68k.cpp. */\n"
          "     if(bh->MapperMake == MD_Make_Cart_Type_ROM)\n     {\n"
          "      XenonOS_FlatROM = cart_rom;\n      XenonOS_FlatROMSize = Cart_ROM_Size < 0x400000 ? Cart_ROM_Size : 0x400000;\n     }\n")
    patch(CARTF, "static void Cleanup(void)\n{\n", "static void Cleanup(void)\n{\n XenonOS_FlatROM = NULL;\t/* XenonOS */\n XenonOS_FlatROMSize = 0;\n")

    # --- md/cart/cart.cpp: no exceptions; the cartridge's memory given to MD.XOA instead of a file.
    patch(CARTF, " try\n {\n  const char *mapper = NULL;", " {\t/* XenonOS: no exceptions. */\n  const char *mapper = NULL;")
    patch(CARTF, "throw MDFN_Error(", "MDFN_Error(\t/* XenonOS: stops MD.XOA (was thrown). */ ", count=3)
    cut(CARTF, " catch(...)\n {\n  Cleanup();\n  throw;\n }\n}\n\nvoid MDCart_LoadNV(void)", "void MDCart_Kill(void)\n",
        "}\n\n/* XenonOS: the cartridge's memory goes to MD.XOA (game_store, game_fetch), not to a file. */\n"
        "void MDCart_LoadNV(void)\n{\n}\n\nvoid MDCart_SaveNV(void)\n{\n}\n\n"
        "uint32 MDCart_NVSize(void)\n{\n return cart_hardware ? cart_hardware->GetNVMemorySize() : 0;\n}\n\n"
        "void MDCart_NVRead(uint8 *out)\n{\n if(cart_hardware)\n  cart_hardware->ReadNVMemory(out);\n}\n\n"
        "void MDCart_NVWrite(const uint8 *in)\n{\n if(cart_hardware)\n  cart_hardware->WriteNVMemory(in);\n}\n\n")
    # A game of more than 4 MiB that the database does not know: its banks as the SSF2 board's (the only board for
    # such sizes, Sega's; other emulators do the same). Its versions of other regions have other product codes.
    patch(CARTF, "  if(!mapper)\n  {\n   if(sram_type == 0x5241f820)",
          "  /* XenonOS: over 4 MiB and not in the database: the SSF2 board's banks. */\n"
          "  if(!mapper && Cart_ROM_Size > 0x400000)\n   mapper = \"SSF2\";\n\n"
          "  if(!mapper)\n  {\n   if(sram_type == 0x5241f820)")
    patch("mednafen/mednafen/md/cart/cart.h", "void MDCart_SaveNV(void);\n",
          "void MDCart_SaveNV(void);\n/* XenonOS: the cartridge's memory, for MD.XOA. */\nuint32 MDCart_NVSize(void);\n"
          "void MDCart_NVRead(uint8 *out);\nvoid MDCart_NVWrite(const uint8 *in);\n")
    patch("mednafen/mednafen/md/cart/map_eeprom.cpp", " if(!found_board_type)\n  throw(0);\n",
          " if(!found_board_type)\n  abort();\t/* XenonOS: was throw(0) (no exceptions). */\n")

    # --- md/header.cpp: the region field read whole. Mednafen reads its first letter only: "JUE" (Japan, USA,
    # Europe) was a Japanese game only, run as one (domestic, 60 Hz), and a European game named so never ran at
    # 50 Hz. Every letter counts (J, U, E), and a hexadecimal digit of the newer headers (A-D, F; E is Europe).
    patch("mednafen/mednafen/md/header.cpp", " ginfo->region_support = get_region_numeric(header[0xF0]);\n",
          " /* XenonOS: the whole field (\"JUE\": the three), not its first letter only. */\n"
          " ginfo->region_support = 0;\n"
          " for(int i = 0; i < 3; i++)\n"
          " {\n"
          "  const uint8 c = MDFN_azupper(header[0xF0 + i]);\n"
          "  if(c == 'J') ginfo->region_support |= REGIONMASK_JAPAN_NTSC;\n"
          "  else if(c == 'U') ginfo->region_support |= REGIONMASK_OVERSEAS_NTSC;\n"
          "  else if(c == 'E') ginfo->region_support |= REGIONMASK_OVERSEAS_PAL;\n"
          "  else if(c >= '0' && c <= '9') ginfo->region_support |= c - '0';\n"
          "  else if(c >= 'A' && c <= 'F') ginfo->region_support |= c - 'A' + 10;\n"
          " }\n")
    patch("mednafen/mednafen/md/header.cpp", "static uint8 get_region_numeric(uint8 code)\n",
          "MDFN_NOWARN_UNUSED static uint8 get_region_numeric(uint8 code)\t/* XenonOS: no longer used. */\n")

    # --- md/genio.cpp, genio.h: the input descriptions for Mednafen's frontend are not needed.
    cut("mednafen/mednafen/md/genio.cpp", "static const std::vector<InputDeviceInfoStruct> InputDeviceInfo =",
        "static void UpdateBusThing(const int32 master_timestamp);\n",
        "/* XenonOS: InputDeviceInfo and MDPortInfo, the descriptions for Mednafen's frontend, are not built. */\n\n")
    patch("mednafen/mednafen/md/genio.h", "MDFN_HIDE extern const std::vector<InputPortInfoStruct> MDPortInfo;\n",
          "/* XenonOS: MDPortInfo is not built. */\n")

    # --- hw_cpu/m68k/m68k.cpp: no exceptions.
    patch("mednafen/mednafen/hw_cpu/m68k/m68k.cpp", "throw MDFN_Error(", "MDFN_Error(\t/* XenonOS: stops MD.XOA (was thrown). */ ")
    # The module only calls Step(): Run() made of Step() keeps one copy of the instructions' big switch (InternalStep
    # is always inlined), half the code and half the time to build.
    patch("mednafen/mednafen/hw_cpu/m68k/m68k.cpp",
          "void NO_INLINE M68K::Run(int32 run_until_time)\n{\n while(MDFN_LIKELY(timestamp < run_until_time))\n  InternalStep();\n}\n",
          "void NO_INLINE M68K::Run(int32 run_until_time)\n{\n /* XenonOS: Step(), not InternalStep() again (one copy of the switch). */\n"
          " while(MDFN_LIKELY(timestamp < run_until_time))\n  Step();\n}\n")

    # --- ymfm: the YM2612 the game talks to makes no sample (md_sound.cpp) but must count them: timer B starts from
    # the low 4 bits of the clocks done (engine_mode_write). skip_clocks counts samples not made.
    patch("ymfm/src/ymfm_fm.h", "\t// return the current status\n\tuint8_t status() const;\n",
          "\t// return the current status\n\tuint8_t status() const;\n\n"
          "\t// XenonOS: count clocks without making samples (MD.XOA's YM2612 that only answers the game)\n"
          "\tvoid skip_clocks(uint32_t count) { m_total_clocks += count; }\n")
    patch("ymfm/src/ymfm_opn.h", "class ym2612\n{\npublic:\n",
          "class ym2612\n{\npublic:\n\t// XenonOS: samples counted, not made (see fm_engine_base::skip_clocks)\n"
          "\tvoid skip_clocks(uint32_t count) { m_fm.skip_clocks(count); }\n\n")

    # --- crabemu_sn76489/sn76489.c: its "context" functions name SMS Plus GX's PSG (psg_sn); MD.XOA keeps its own.
    patch("crabemu_sn76489/sn76489.c", "void SN76489_SetContext(uint8_t* data)\n{\n    memcpy(&psg_sn, data, sizeof(sn76489_t));\n}\n",
          "/* XenonOS: SN76489_SetContext (SMS Plus GX's psg_sn) is not built: MD.XOA keeps its PSG itself. */\n")


def main():
    n = copy_all()
    patch_all()
    changed = write_out()
    print("%d fichiers repris dans %s (%d changes), corrections faites" % (n, OUT, changed))
    return 0


if __name__ == "__main__":
    sys.exit(main())
