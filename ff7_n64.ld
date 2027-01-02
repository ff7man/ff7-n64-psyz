OUTPUT_FORMAT ("elf32-bigmips", "elf32-bigmips", "elf32-littlemips")
OUTPUT_ARCH (mips)
EXTERN (_start)
ENTRY (_start)

PHDRS
{
    irq PT_LOAD AT ( 0x80000000 );
    boot PT_LOAD AT ( 0x80000400 );
    main PT_LOAD;
}

SECTIONS {
    .intvectors 0x80000000 : {
        . = ALIGN(32);
        KEEP(*(.intvectors))
        __intvectors_end = .;
    } :irq

    .boot 0x80000400 : {
        KEEP(*(.boot))
        . = ALIGN(16);
    } :boot

    /* 0x80010000 .. 0x80200000 is reserved for PS1 RAM (AT_PS1 symbols & buffers) */

    /* The seven minigames are overlays (src/pc/mini_ovl.c): only one runs at
       a time, and no field, battle or world code runs meanwhile, so they all
       link at 0x80200000, over the battle and world primitive buffers. build.sh
       moves each .ovl_<name> out of the ELF into the ROM filesystem. These
       rules come first so that the generic ones below do not take the
       minigame objects. */
    .ovl_highway 0x80200000 : AT(0x90000000) {
        __ovl_highway_start = .;
        *pc/mini/highway/*.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        *pc/mini_highway.c.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        . = ALIGN(16);
        __ovl_highway_data_end = .;
    } :NONE
    .ovl_highway_bss __ovl_highway_data_end (NOLOAD) : AT(0x90080000) {
        *pc/mini/highway/*.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        *pc/mini_highway.c.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        . = ALIGN(16);
        __ovl_highway_end = .;
    } :NONE
    .ovl_chocobo 0x80200000 : AT(0x90100000) {
        __ovl_chocobo_start = .;
        *pc/mini/chocobo/*.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        *pc/mini_chocobo.c.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        . = ALIGN(16);
        __ovl_chocobo_data_end = .;
    } :NONE
    .ovl_chocobo_bss __ovl_chocobo_data_end (NOLOAD) : AT(0x90180000) {
        *pc/mini/chocobo/*.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        *pc/mini_chocobo.c.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        . = ALIGN(16);
        __ovl_chocobo_end = .;
    } :NONE
    .ovl_snobo 0x80200000 : AT(0x90200000) {
        __ovl_snobo_start = .;
        *pc/mini/snobo/*.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        *pc/mini_snobo.c.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        . = ALIGN(16);
        __ovl_snobo_data_end = .;
    } :NONE
    .ovl_snobo_bss __ovl_snobo_data_end (NOLOAD) : AT(0x90280000) {
        *pc/mini/snobo/*.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        *pc/mini_snobo.c.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        . = ALIGN(16);
        __ovl_snobo_end = .;
    } :NONE
    .ovl_snobo2 0x80200000 : AT(0x90300000) {
        __ovl_snobo2_start = .;
        *pc/mini/snobo2/*.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        *pc/mini_snobo2.c.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        . = ALIGN(16);
        __ovl_snobo2_data_end = .;
    } :NONE
    .ovl_snobo2_bss __ovl_snobo2_data_end (NOLOAD) : AT(0x90380000) {
        *pc/mini/snobo2/*.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        *pc/mini_snobo2.c.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        . = ALIGN(16);
        __ovl_snobo2_end = .;
    } :NONE
    .ovl_condor 0x80200000 : AT(0x90400000) {
        __ovl_condor_start = .;
        *pc/mini/condor/*.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        *pc/mini_condor.c.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        . = ALIGN(16);
        __ovl_condor_data_end = .;
    } :NONE
    .ovl_condor_bss __ovl_condor_data_end (NOLOAD) : AT(0x90480000) {
        *pc/mini/condor/*.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        *pc/mini_condor.c.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        . = ALIGN(16);
        __ovl_condor_end = .;
    } :NONE
    .ovl_jet 0x80200000 : AT(0x90500000) {
        __ovl_jet_start = .;
        *pc/mini/jet/*.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        *pc/mini_jet.c.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        . = ALIGN(16);
        __ovl_jet_data_end = .;
    } :NONE
    .ovl_jet_bss __ovl_jet_data_end (NOLOAD) : AT(0x90580000) {
        *pc/mini/jet/*.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        *pc/mini_jet.c.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        . = ALIGN(16);
        __ovl_jet_end = .;
    } :NONE
    .ovl_submar 0x80200000 : AT(0x90600000) {
        __ovl_submar_start = .;
        *pc/mini/submar/*.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        *pc/mini_submar.c.obj(.text .text.* .rodata .rodata.* .rdata .data .data.* .sdata .sdata.*)
        . = ALIGN(16);
        __ovl_submar_data_end = .;
    } :NONE
    .ovl_submar_bss __ovl_submar_data_end (NOLOAD) : AT(0x90680000) {
        *pc/mini/submar/*.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        *pc/mini_submar.c.obj(.sbss .sbss.* .scommon .bss .bss.* COMMON)
        . = ALIGN(16);
        __ovl_submar_end = .;
    } :NONE

    /* the shared region, as large as its buffers or the largest minigame */
    .ovlregion 0x80200000 (NOLOAD) : {
        __ovlregion_start = .;
        *(.bss.g_WmSetModelPackets)
        *(.bss.g_WmTerrainPrims)
        . = MAX(., ABSOLUTE(__ovl_highway_end) - ABSOLUTE(__ovlregion_start));
        . = MAX(., ABSOLUTE(__ovl_chocobo_end) - ABSOLUTE(__ovlregion_start));
        . = MAX(., ABSOLUTE(__ovl_snobo_end) - ABSOLUTE(__ovlregion_start));
        . = MAX(., ABSOLUTE(__ovl_snobo2_end) - ABSOLUTE(__ovlregion_start));
        . = MAX(., ABSOLUTE(__ovl_condor_end) - ABSOLUTE(__ovlregion_start));
        . = MAX(., ABSOLUTE(__ovl_jet_end) - ABSOLUTE(__ovlregion_start));
        . = MAX(., ABSOLUTE(__ovl_submar_end) - ABSOLUTE(__ovlregion_start));
        . = ALIGN(16);
        __ovlregion_end = .;
    } :NONE


    .text __ovlregion_end : AT(__ovlregion_end) {
        __text_start = .;
        *(.text)
        *(.text.*)
        KEEP(*(keep.text.*))
        *(.init)
        *(.fini)
        *(.gnu.linkonce.t.*)
        . = ALIGN(16);
        __text_end = .;
    } :main

    .eh_frame_hdr : { *(.eh_frame_hdr) }
    .eh_frame : {
        __EH_FRAME_BEGIN__ = .;
        KEEP (*(.eh_frame))
    }
    .gcc_except_table : { *(.gcc_except_table*) }
    .jcr : { KEEP (*(.jcr)) }

    .rodata : {
        *(.rdata)
        *(.rodata)
        *(.rodata.*)
        KEEP(*(keep.rodata.*))
        *(.gnu.linkonce.r.*)
        . = ALIGN(4);
        __tdata_align = .;
        LONG (ALIGNOF(.tdata));
        . = ALIGN(8);
    }

    . = ALIGN(4);

    .ctors : {
        __CTOR_LIST__ = .;
        KEEP(*(EXCLUDE_FILE (*crtend.o) .ctors))
        KEEP(*(SORT(.ctors.*)))
        KEEP(*crtend.o(.ctors))
        __CTOR_END__ = .;
    }

    . = ALIGN(8);

    .data : {
        __data_start = .;
        *(.data)
        *(.data.*)
        KEEP(*(keep.data.*))
        *(.gnu.linkonce.d.*)
        . = ALIGN(8);
    }

    .tdata : {
        __tls_base = .;
        __tdata_start = .;
        *(.tdata)
        *(.tdata.*)
        *(.gnu.linkonce.td.*)
        __tdata_end = .;
    }

    .tbss : {
        __tbss_start = .;
        *(.tbss)
        *(.tbss.*)
        *(.gnu.linkonce.tb.*)
        . = ALIGN(8);
        __tbss_end = .;
        __tls_end = .;
    }

    . = .+(__tbss_end-__tbss_start);

    .sdata : {
        _gp = . + 0x8000;
        *(.sdata)
        *(.sdata.*)
        *(.gnu.linkonce.s.*)
        . = ALIGN(8);
    }

    .lit8 : {
        *(.lit8)
        . = ALIGN(8);
    }
    .lit4 : {
        *(.lit4)
        . = ALIGN(8);
    }

    . = ALIGN(8);
    __data_end = .;

    . = ALIGN(8);
    __rom_end = .;

    .sbss : {
        __bss_start = .;
        *(.sbss)
        *(.sbss.*)
        *(.gnu.linkonce.sb.*)
        *(.scommon)
        *(.scommon.*)
    }

    . = ALIGN(8);
    .bss : {
        *(.bss)
        *(.bss*)
        *(.gnu.linkonce.b.*)
        *(COMMON)
        . = ALIGN(8);
        __th_tdata_copy = .;
        . = .+(__tdata_end-__tdata_start);
        . = ALIGN(8);
        __bss_end = .;
    }

    . = ALIGN(8);
    end = .;
    _end = .;
}

/* no overlay may refer to another: only one is loaded */
NOCROSSREFS(.ovl_highway .ovl_chocobo .ovl_snobo .ovl_snobo2 .ovl_condor .ovl_jet .ovl_submar)

ASSERT(__ovl_highway_end <= __ovlregion_end, "minigame highway exceeds the overlay region")
ASSERT(__ovl_chocobo_end <= __ovlregion_end, "minigame chocobo exceeds the overlay region")
ASSERT(__ovl_snobo_end <= __ovlregion_end, "minigame snobo exceeds the overlay region")
ASSERT(__ovl_snobo2_end <= __ovlregion_end, "minigame snobo2 exceeds the overlay region")
ASSERT(__ovl_condor_end <= __ovlregion_end, "minigame condor exceeds the overlay region")
ASSERT(__ovl_jet_end <= __ovlregion_end, "minigame jet exceeds the overlay region")
ASSERT(__ovl_submar_end <= __ovlregion_end, "minigame submar exceeds the overlay region")
ASSERT(end <= 0x80800000 - 64*1024 - 1024, "ERROR: the generated ELF is too big for 8 MiB Expansion Pak N64 memory")
