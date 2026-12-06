; ---------------------------------------------------------------------------
; baffademo.asm - baffanes demo cartridge (NROM-128: 16K PRG at $C000, 8K CHR)
;
;   python3 tools/mkdemo.py          (assembles this file and writes
;                                     roms/baffademo.nes with the CHR tiles)
;   ./bin/baffanes roms/baffademo.nes
;
; A ball (sprite) moved with the D-pad over a title screen:
;   A        beep (pulse 1, pitch from the ball height)
;   B        noise
;   Select   next color scheme
;   Start    scroll the screen on / off
; Exercises NMI, OAM DMA, controller reads, palette writes, PPUSCROLL and
; the APU (pulse, noise).
; ---------------------------------------------------------------------------

PPUCTRL   = $2000
PPUMASK   = $2001
PPUSTATUS = $2002
OAMADDR   = $2003
PPUSCROLL = $2005
PPUADDR   = $2006
PPUDATA   = $2007
SQ1_VOL   = $4000
SQ1_SWEEP = $4001
SQ1_LO    = $4002
SQ1_HI    = $4003
NOISE_VOL = $400C
NOISE_LO  = $400E
NOISE_HI  = $400F
OAMDMA    = $4014
SND_CHN   = $4015
JOY1      = $4016
JOY2      = $4017

; zero page
FRAME     = $00         ; NMI counter
PAD       = $01         ; buttons now (A B Sel Start Up Down Left Right = bit 7..0)
PADOLD    = $02
PRESSED   = $03         ; new presses this frame
BX        = $04         ; ball x
BY        = $05         ; ball y
SCHEME    = $06         ; color scheme 0-3
SCROLLON  = $07
SCROLLX   = $08
PALDIRTY  = $09
PTR       = $0A         ; 2 bytes
TMP       = $0C

OAM       = $0200       ; sprite buffer (DMA page 2)

        ORG $C000

; ---------------------------------------------------------------------------
Reset:  sei
        cld
        ldx #$40
        stx JOY2                ; APU frame IRQ off
        ldx #$FF
        txs
        inx                     ; X = 0
        stx PPUCTRL             ; NMI off
        stx PPUMASK             ; rendering off
        stx $4010               ; DMC IRQ off
        bit PPUSTATUS
VWait1: bit PPUSTATUS           ; first vblank: PPU warming up
        bpl VWait1
        txa
ClrRam: sta $0000,x
        sta $0100,x
        sta $0300,x
        sta $0400,x
        sta $0500,x
        sta $0600,x
        sta $0700,x
        lda #$FF
        sta OAM,x               ; sprites off screen
        lda #0
        inx
        bne ClrRam
VWait2: bit PPUSTATUS
        bpl VWait2

        lda #120
        sta BX
        lda #128
        sta BY
        jsr LoadPalette
        jsr DrawScreen

        lda #$0F                ; pulse 1, pulse 2, triangle, noise on
        sta SND_CHN

        bit PPUSTATUS
        lda #0
        sta PPUSCROLL
        sta PPUSCROLL
        lda #%10001000          ; NMI on, sprites at $1000, background at $0000
        sta PPUCTRL
        lda #%00011110          ; background and sprites, left column too
        sta PPUMASK

; ---------------------------------------------------------------------------
Main:   lda FRAME
Wait:   cmp FRAME               ; wait for the next NMI
        beq Wait

        jsr ReadPad
        jsr MoveBall
        jsr Buttons
        jsr UpdateOam
        lda SCROLLON
        beq Main
        inc SCROLLX
        jmp Main

; ---------------------------------------------------------------------------
ReadPad:
        lda PAD
        sta PADOLD
        lda #1
        sta JOY1                ; strobe
        lda #0
        sta JOY1
        ldx #8
RdLoop: lda JOY1
        lsr a                   ; bit 0 -> carry
        rol PAD
        dex
        bne RdLoop
        lda PADOLD
        eor #$FF
        and PAD
        sta PRESSED
        rts

MoveBall:
        lda PAD
        and #$01                ; right
        beq MB1
        lda BX
        cmp #240
        bcs MB1
        inc BX
        inc BX
MB1:    lda PAD
        and #$02                ; left
        beq MB2
        lda BX
        cmp #10
        bcc MB2
        dec BX
        dec BX
MB2:    lda PAD
        and #$04                ; down
        beq MB3
        lda BY
        cmp #208
        bcs MB3
        inc BY
        inc BY
MB3:    lda PAD
        and #$08                ; up
        beq MB4
        lda BY
        cmp #24
        bcc MB4
        dec BY
        dec BY
MB4:    rts

Buttons:
        lda PRESSED
        and #$80                ; A: beep, higher when the ball is higher
        beq BT1
        lda #%10111111          ; duty 50%, constant volume 15
        sta SQ1_VOL
        lda #0
        sta SQ1_SWEEP
        lda BY
        sta SQ1_LO
        lda #%01000001          ; length, period high = 1
        sta SQ1_HI
BT1:    lda PRESSED
        and #$40                ; B: noise burst
        beq BT2
        lda #%00011100          ; constant volume 12
        sta NOISE_VOL
        lda #$04
        sta NOISE_LO
        lda #%00100000
        sta NOISE_HI
BT2:    lda PRESSED
        and #$20                ; Select: next color scheme
        beq BT3
        lda SCHEME
        clc
        adc #1
        and #3
        sta SCHEME
        lda #1
        sta PALDIRTY
BT3:    lda PRESSED
        and #$10                ; Start: scrolling on/off
        beq BT4
        lda SCROLLON
        eor #1
        sta SCROLLON
        bne BT4
        lda #0
        sta SCROLLX
BT4:    rts

; four sprites make the 16x16 ball
UpdateOam:
        ldx #0
        ldy #0
UO1:    lda BY
        clc
        adc BallDY,y
        sta OAM,x
        lda BallTile,y
        sta OAM+1,x
        lda #0                  ; palette 4, in front
        sta OAM+2,x
        lda BX
        clc
        adc BallDX,y
        sta OAM+3,x
        inx
        inx
        inx
        inx
        iny
        cpy #4
        bne UO1
        rts

BallDY:   .byte 0, 0, 8, 8
BallDX:   .byte 0, 8, 0, 8
BallTile: .byte $00, $01, $02, $03

; ---------------------------------------------------------------------------
LoadPalette:
        lda PPUSTATUS
        lda #$3F
        sta PPUADDR
        lda #$00
        sta PPUADDR
        lda SCHEME
        asl a
        asl a
        asl a
        asl a
        asl a                   ; scheme * 32
        tax
        ldy #32
LP1:    lda Palettes,x
        sta PPUDATA
        inx
        dey
        bne LP1
        rts

Palettes:
        ; scheme 0: blue sky
        .byte $11,$30,$27,$16, $11,$30,$21,$0F, $11,$28,$18,$08, $11,$30,$10,$00
        .byte $11,$16,$27,$30, $11,$1A,$2A,$30, $11,$12,$22,$30, $11,$14,$24,$30
        ; scheme 1: night
        .byte $0F,$30,$2C,$1C, $0F,$30,$21,$11, $0F,$38,$28,$18, $0F,$30,$10,$00
        .byte $0F,$28,$38,$30, $0F,$1A,$2A,$30, $0F,$12,$22,$30, $0F,$14,$24,$30
        ; scheme 2: grass
        .byte $1A,$30,$37,$07, $1A,$30,$2B,$0B, $1A,$38,$28,$18, $1A,$30,$10,$00
        .byte $1A,$06,$16,$30, $1A,$1A,$2A,$30, $1A,$12,$22,$30, $1A,$14,$24,$30
        ; scheme 3: sunset
        .byte $16,$30,$27,$0F, $16,$37,$28,$07, $16,$38,$28,$18, $16,$30,$10,$00
        .byte $16,$11,$21,$30, $16,$1A,$2A,$30, $16,$12,$22,$30, $16,$14,$24,$30

; ---------------------------------------------------------------------------
; nametable 0: brick border at the top and bottom, the texts in between
DrawScreen:
        lda PPUSTATUS
        lda #$20
        sta PPUADDR
        lda #$00
        sta PPUADDR
        ldx #0                  ; 960 tiles: clear
        ldy #4
        lda #$20                ; space
DS1:    sta PPUDATA
        inx
        bne DS1
        dey
        bne DS1
        ; bricks: rows 1-2 and 26-27
        lda #$20
        ldx #$20
        jsr Bricks
        lda #$23
        ldx #$40
        jsr Bricks
        ; texts: table of (address hi, lo, string ..., 0), ends with $FF
        ldx #0
DS2:    lda Texts,x
        cmp #$FF
        beq DS4
        sta PPUADDR
        inx
        lda Texts,x
        sta PPUADDR
        inx
DS3:    lda Texts,x
        inx
        cmp #0
        beq DS2
        sta PPUDATA
        jmp DS3
DS4:    ; attributes: palette 1 for the title rows, 2 for the bricks
        lda #$23
        sta PPUADDR
        lda #$C0
        sta PPUADDR
        ldx #0
DS5:    lda Attrs,x
        sta PPUDATA
        inx
        cpx #64
        bne DS5
        rts

; two rows of bricks at PPU address A:X
Bricks: sta TMP
        lda PPUSTATUS
        lda TMP
        sta PPUADDR
        stx PPUADDR
        ldx #32
BR1:    lda #$80
        sta PPUDATA
        lda #$81
        sta PPUDATA
        dex
        dex
        bne BR1
        ldx #32
BR2:    lda #$81
        sta PPUDATA
        lda #$80
        sta PPUDATA
        dex
        dex
        bne BR2
        rts

Texts:
        .byte $21,$0C, "BAFFANES", 0
        .byte $21,$47, "NES EMULATOR DEMO", 0
        .byte $22,$04, "ARROWS  MOVE THE BALL", 0
        .byte $22,$44, "A BEEP       B NOISE", 0
        .byte $22,$84, "SELECT COLORS", 0
        .byte $22,$C4, "START  SCROLL", 0
        .byte $23,$04, "BAFFA-6502.BAFFASOFT.COM.BR", 0
        .byte $FF

Attrs:
        .fill 8, $AA            ; tile rows 0-3: bricks (palette 2)
        .fill 8, $00
        .fill 8, $55            ; tile rows 8-11: title (palette 1)
        .fill 8, $00
        .fill 8, $00
        .fill 8, $00
        .fill 8, $A0            ; tile rows 26-27: bricks (palette 2)
        .fill 8, $00

; ---------------------------------------------------------------------------
Nmi:    pha
        txa
        pha
        tya
        pha
        lda #0
        sta OAMADDR
        lda #>OAM
        sta OAMDMA              ; sprites
        lda PALDIRTY
        beq NM1
        jsr LoadPalette
        lda #0
        sta PALDIRTY
NM1:    lda PPUSTATUS
        lda SCROLLX
        sta PPUSCROLL
        lda #0
        sta PPUSCROLL
        lda #%10001000
        sta PPUCTRL
        inc FRAME
        pla
        tay
        pla
        tax
        pla
Irq:    rti

        ORG $FFFA
        .word Nmi, Reset, Irq
