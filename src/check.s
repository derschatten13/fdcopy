; Fast verify for CMD FD-2000/4000: the drive calculates a CRC-16 for each block.
; Only reads the disk. BUF = first of four reserved buffers (page 3+BUF, job slot BUF).
; Uses free drive RAM only: $3800-$3FFF and $F8-$FF.
;
; This file is part of fdcopy (GNU GPL version 2 or later).
.setcpu "65C02"
jobs  = $28+BUF
hdrs  = $2800+2*BUF
ptr   = $F8
crclo = $FA
crchi = $FB
todo  = $FC
res   = $FD
grp   = $FE
slot  = $FF
tablo = $3A00           ; CRC table, loaded by the host
tabhi = $3B00
outlo = $3C00           ; CRCs of the blocks
outhi = $3D00
track = $3E00           ; parameters: track, first sector, number of blocks (1-128)
sect  = $3E01
count = $3E02
stat  = $3E03           ; result: $A5 or job error, followed by a CRC over all CRCs
.org $3800
        cld
        stz res
        lda count
        sta todo
loop:   lda sect                ; up to four blocks, not crossing a physical sector
        and #3
        eor #3
        inc a
        cmp todo
        bcc ok
        lda todo
ok:     sta grp
        ldx #0
submit: txa
        asl
        tay
        lda track
        sta hdrs,y
        lda sect
        sta hdrs+1,y
        inc sect
        lda #$80                ; job "read logical block"
        sta jobs,x
        inx
        cpx grp
        bne submit
        cli
        stz ptr
        lda #3+BUF
        sta ptr+1
        ldx #0
next:   stx slot
wait:   lda jobs,x
        bmi wait
        cmp #2
        bcs fail
        lda #$FF
        sta crclo
        sta crchi
        ldy #0
byte:   lda (ptr),y
        eor crchi
        tax
        lda crclo
        eor tabhi,x
        sta crchi
        lda tablo,x
        sta crclo
        iny
        bne byte
        ldx res
        lda crclo
        sta outlo,x
        lda crchi
        sta outhi,x
        inc res
        inc ptr+1
        ldx slot
        inx
        cpx grp
        bne next
        lda todo
        sec
        sbc grp
        sta todo
        bne loop
        lda #$FF                ; CRC over all CRCs
        sta crclo
        sta crchi
        lda #>outlo
        jsr total
        lda #>outhi
        jsr total
        lda crclo
        sta stat+1
        lda crchi
        sta stat+2
        lda #$A5
fail:   sta stat
        rts
total:  sta ptr+1
        ldy #0
tbyte:  lda (ptr),y
        eor crchi
        tax
        lda crclo
        eor tabhi,x
        sta crchi
        lda tablo,x
        sta crclo
        iny
        cpy res
        bne tbyte
        rts
