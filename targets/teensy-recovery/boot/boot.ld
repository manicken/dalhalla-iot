/* The boot selector (boot.c + Teensyduino's bootdata.c): flash only, no RAM data (asserted), its stack is set in
   ResetHandler. The headers are placed as in Teensyduino's imxrt1062_t41.ld (FlexSPI config at 0, IVT at 0x1000). */
MEMORY
{
	FLASH (rx): ORIGIN = 0x60000000, LENGTH = 64K
}

ENTRY(ImageVectorTable)

SECTIONS
{
	.text.headers : {
		KEEP(*(.flashconfig))
		FILL(0xFF)
		. = ORIGIN(FLASH) + 0x1000;
		KEEP(*(.ivt))
		KEEP(*(.bootdata))
		. = ALIGN(1024);
	} > FLASH

	.text.code : {
		KEEP(*(.startup))
		*(.text*)
		*(.rodata*)
		. = ALIGN(4);
	} > FLASH

	.data : { *(.data*) } > FLASH
	.bss : { *(.bss*) *(COMMON) } > FLASH

	.text.csf : {
		FILL(0xFF)
		. = ALIGN(1024);
		KEEP(*(.csf))
		__text_csf_end = .;
	} > FLASH

	/DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }

	ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0, "the boot selector must not have RAM data (nothing initializes it)")

	_flashimagelen = __text_csf_end - ORIGIN(FLASH);
	_estack = 0x20278000;
}
