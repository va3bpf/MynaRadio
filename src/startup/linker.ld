/* The stock bootloader owns 0x08000000-0x08002FFF, starts the app at 0x08003000, and checks the model tag at image
   offsets 0x3E0 and 0x7E0. The app stays below 0x08080000 (stock menu icons) and 0x080F0000 (stock marker sector). */
ENTRY(Reset_Handler)
MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08003000, LENGTH = 500K
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 95K
  KEEP  (rw)  : ORIGIN = 0x20017C00, LENGTH = 1K   /* crash record: above anything the bootloader uses */
}
_estack = ORIGIN(RAM) + LENGTH(RAM);
MODE_ROOM = 19160;                                           /* app/dsp.c checks it */
SECTIONS
{
  .vectors ORIGIN(FLASH)         : { KEEP(*(.vectors)) } > FLASH
  .tag0    ORIGIN(FLASH) + 0x3E0 : { KEEP(*(.model_tag0)) } > FLASH
  .tag1    ORIGIN(FLASH) + 0x7E0 : { KEEP(*(.model_tag1)) } > FLASH
  /* Only the first 256 KB of the flash are as fast as the core; beyond, a read takes some 30 times as long. So what is
     drawn, printed or looked up now and then goes there. It stands first here because the first pattern that fits wins. */
  .cold    0x08040000 : {
    *font*(.rodata .rodata.*) *roboto*(.rodata .rodata.*) *saira*(.rodata .rodata.*)
    *params.c.obj(.text .text.* .rodata .rodata.*)
    *monitor.c.obj(.text .text.* .rodata .rodata.*)
    *ui.c.obj(.text .text.* .rodata .rodata.*)
    *view.c.obj(.text .text.* .rodata .rodata.*) */ui/gps.c.obj(.text .text.* .rodata .rodata.*) */ui/gpsview.c.obj(.text .text.* .rodata .rodata.*) */app/clock.c.obj(.text .text.* .rodata .rodata.*) */logo.c.obj(.text .text.* .rodata .rodata.*)
    */radioview.c.obj(.text .text.* .rodata .rodata.*) */aprsview.c.obj(.text .text.* .rodata .rodata.*) */satview.c.obj(.text .text.* .rodata .rodata.*) */bcast.c.obj(.text .text.* .rodata .rodata.*) */app/aprs.c.obj(.text .text.* .rodata .rodata.*) */sats.c.obj(.text .text.* .rodata .rodata.*)
    */packet.c.obj(.text .text.* .rodata .rodata.*) */rds.c.obj(.text .text.* .rodata .rodata.*) */si4732.c.obj(.text .text.* .rodata .rodata.*)
    *fontflash.c.obj(.text .text.* .rodata .rodata.*) */text.c.obj(.text .text.* .rodata .rodata.*) */res.c.obj(.text .text.* .rodata .rodata.*) */ids.c.obj(.text .text.* .rodata .rodata.*)
    *modes_tx.c.obj(.text.block .text.ldu .text.tail .text.dibits .text.bits .text.modes_tx_begin .rodata .rodata.*) *modes_pulse.c.obj(.rodata .rodata.*)      /* once a block of symbols; a pulse is copied */
    *modes_front.c.obj(.text.front_start) *wf_atan2.o(.text .text.* .rodata .rodata.*) *ef_atan2.o(.text .text.* .rodata .rodata.*) *sf_atan.o(.text .text.* .rodata .rodata.*) *wf_acos.o(.text .text.* .rodata .rodata.*) *ef_acos.o(.text .text.* .rodata .rodata.*) *wf_fmod.o(.text .text.* .rodata .rodata.*) *ef_fmod.o(.text .text.* .rodata .rodata.*) *kf_rem_pio2.o(.text .text.* .rodata .rodata.*) *ef_rem_pio2.o(.text .text.* .rodata .rodata.*)
    *afsk.c.obj(.text.afsk_out* .text.next .text.afsk_init .rodata.str*)
    *config.c.obj(.text .text.* .rodata .rodata.*) *codeplug.c.obj(.text .text.* .rodata .rodata.*) *ring.c.obj(.text .text.* .rodata .rodata.*)
    *main.c.obj(.text .text.* .rodata .rodata.*)
    *ssb_rx.c.obj(.text.ssb_init .rodata .rodata.*) *ssb_tx.c.obj(.text.ssb_tx_begin .text.window .text.sinc .rodata .rodata.*) *bk4829.c.obj(.text.bk_fm_tx .text.bk_speech .text.bk_mic .text.bk_exciter_off .text.bk_init .text.bk_stream .rodata .rodata.*) *tx.c.obj(.text.bk_turns_with .text.exciter_on .text.exciter_fm .text.exciter_drive .text.bk_exciter .text.drive_ready .text.begin)
    *talk.c.obj(.text.talk_begin) *hw.c.obj(.text.board_init) *uart.c.obj(.text.uart_init) *light.c.obj(.text.light_set) *lcd.c.obj(.text.lcd_init) *adc.c.obj(.text.adc_battery .text.adc_shared) *hw.c.obj(.text.board_early) *wire.c.obj(.text.wire_start)
    *p25_tsbk.c.obj(.text .text.* .rodata .rodata.*)
    *ambe_tables.c.obj(.rodata.*PRBA* .rodata.*HOC* .rodata.AmbeGolayErr .rodata.AmbeLmprbl)
    *imbe_tables.c.obj(.rodata.ImbeBo .rodata.ImbeHoba .rodata.ImbeBaStepQ24)
    . = ALIGN(4);
  } > FLASH
  .text    ORIGIN(FLASH) + 0x800 : { *(.text .text.*) *(.fast) *(.rodata .rodata.*) . = ALIGN(4); _text_end = .; } > FLASH
  .ARM.exidx : { *(.ARM.exidx*) } > FLASH
  .data ALIGN(ORIGIN(RAM), 4) : AT(ALIGN(LOADADDR(.cold) + SIZEOF(.cold), 4)) {      /* copied once, from the slow flash */
    _sdata = .; *(.data .data.*) . = ALIGN(4); _edata = .; } > RAM
  _sidata = LOADADDR(.data);
  /* What only receiving needs and what only transmitting needs, on one another: app/talk.c clears it at each change. */
  . = ALIGN(8);
  _sbss = .;
  OVERLAY : NOCROSSREFS {
    .bss_rx {
      *(.bss.rx_only)
      . = ALIGN(8);
      _mode_start = .;                                       /* the mode's own: DMR's, or modes/modes_rx.c's */
      *(.bss.dmr_only) *dmr_call.c.obj(.bss .bss.*) *size.c.obj(.bss .bss.*)
      . = MAX(., _mode_start + MODE_ROOM);
    }
    .bss_fm {                                                /* over the mode's own, too: FM's receiver, APRS, and what the pages keep that only work with FM */
      . = . + (_mode_start - ADDR(.bss_rx));
      *(.bss.fm_only)
      _fm_end = .;
    }
    .bss_tx { *(.bss.tx_only) *ambe_enc.c.obj(.bss .bss.*) *imbe_ana.c.obj(.bss.fit .bss.spec_e .bss.sr* .bss.si*) }
  } > RAM
  _shared_end = .;
  . = ALIGN(8);
  OVERLAY : {                                                /* the vocoders' scratch: one is at work at a time */
    .bss_scratch0 { *ambe_frame.c.obj(.bss.ambe_scratch) }
    .bss_scratch1 { *imbe_dec.c.obj(.bss.imbe_scratch) }
    .bss_scratch2 { *imbe_ana.c.obj(.bss.imbea_scratch) }
  } > RAM
  _scratch_end = ADDR(.bss_scratch0) + MAX(SIZEOF(.bss_scratch0), MAX(SIZEOF(.bss_scratch1), SIZEOF(.bss_scratch2)));     /* OVERLAY forgets the largest if an empty one follows */
  .bss ALIGN(_scratch_end, 8) (NOLOAD) : { *(.bss .bss.*) *(COMMON) . = ALIGN(4); _ebss = .; end = .; } > RAM
  .keep (NOLOAD) : { *(.keep) } > KEEP
  /DISCARD/ : { *(.init .fini .init_array* .fini_array* .ctors .dtors .eh_frame*) }
}
ASSERT(_ebss + 2048 <= _estack, "less than 2 KB left for the main stack")
ASSERT(_sidata + SIZEOF(.data) <= ORIGIN(FLASH) + LENGTH(FLASH), "the flash is full")
ASSERT(_text_end <= 0x08040000, "the fast flash is full: more must go to .cold")
ASSERT(ADDR(.bss) >= _shared_end && _shared_end >= ADDR(.bss_tx) + SIZEOF(.bss_tx) && _shared_end >= ADDR(.bss_rx) + SIZEOF(.bss_rx) && _shared_end >= _fm_end, "the overlays")
