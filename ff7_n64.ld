OUTPUT_FORMAT ("elf32-bigmips", "elf32-bigmips", "elf32-littlemips")
OUTPUT_ARCH (mips)
EXTERN (_start)
ENTRY (_start)

PHDRS
{
    irq PT_LOAD AT ( 0x80000000 );
    boot PT_LOAD AT ( 0x80000400 );
    main PT_LOAD AT ( 0x80200000 );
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

    .text 0x80200000 : {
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

ASSERT(end <= 0x80800000 - 64*1024 - 1024, "ERROR: the generated ELF is too big for 8 MiB Expansion Pak N64 memory")
