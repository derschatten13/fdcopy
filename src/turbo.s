; Fast loader for CMD FD-2000/4000, "serial 2" protocol of OpenCBM/xum1541.
; BUF = first of four reserved buffers (page 3+BUF, job slot BUF)
;
; The routines gbyte and sbyte are derived from OpenCBM (s2w-1581.a65, s2r-1581.a65),
; which carry the following notice:
;
; Copyright 1999 Michael Klein <michael(dot)klein(at)puffin(dot)lb(dot)shuttle(dot)de>
; All rights reserved.
;
; This file is part of OpenCBM
;
; Redistribution and use in source and binary forms, with or without
; modification, are permitted provided that the following conditions are met:
;
;     * Redistributions of source code must retain the above copyright
;       notice, this list of conditions and the following disclaimer.
;     * Redistributions in binary form must reproduce the above copyright
;       notice, this list of conditions and the following disclaimer in
;       the documentation and/or other materials provided with the
;       distribution.
;     * Neither the name of the OpenCBM team nor the names of its
;       contributors may be used to endorse or promote products derived
;       from this software without specific prior written permission.
;
; THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
; IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
; TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
; PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
; OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
; EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
; PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
; PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
; LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
; NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
; SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
;
.setcpu "65C02"
port  = $4001
ifr   = $400D
ier   = $400E
jobs  = $28+BUF
hdrs  = $2800+2*BUF
tmp   = $F8
ptr   = $F9
chk1  = $FB
chk2  = $FC
cnt   = $FD
stat  = $FE
hdr   = $3B00          ; command, track, sector, count
oldie = $3B04
code  = $3B05
; GET and PUT transfer one byte via tmp, unrolled for speed. A is clobbered.
.macro GET2
.local g0,g1
g0:     lda port
        bmi g0
        lda port                ; DATA is stable when ATN changes, read it once more to be safe
        lsr
        ror tmp
        stz port
g1:     lda port
        bpl g1
        lda port
        lsr
        ror tmp
        lda #$18
        sta port
.endmacro
.macro GET
        GET2
        GET2
        GET2
        GET2
        lda tmp
.endmacro
.macro PUT2
.local b1,b2
        lda #0
        lsr tmp
        rol
        asl
        sta port
b1:     lda port
        bmi b1
        lda #6
        lsr tmp
        rol
        asl
        sta port
b2:     lda port
        bpl b2
.endmacro
.macro PUT
        sta tmp
        PUT2
        PUT2
        PUT2
        PUT2
        lda #$18
        sta port
.endmacro
.org $3800
        sei
        cld
        lda ier
        and #1
        sta oldie
        lda #1
        sta ier                 ; disable ATN interrupt (CA2)
        lda #4
w0:     bit port                ; CLK released?
        bne w0
        lda #8
        sta port                ; set CLK: ready
w1:     lda port
        bpl w1                  ; wait for ATN
main:   ldy #0
h:      jsr gbyte
        sta hdr,y
        iny
        cpy #4
        bne h
        lda hdr
        beq quitj
        cmp #3
        beq read
        jsr first
        stz chk1
        stz chk2
        jmp rx
quitj:  jmp quit
read:   lda #$80                ; read blocks and send them with a checksum
        jsr jobn
        pha
        jsr sbyte
        pla
        cmp #2
        bcc rok
        jmp main
rok:
        jsr first
        stz chk1
        stz chk2
rd:     lda (ptr),y
        clc
        adc chk1
        sta chk1
        adc chk2
        sta chk2
        lda (ptr),y
        PUT
        iny
        beq rdp
        jmp rd
rdp:    inc ptr+1
        dec cnt
        beq rde
        jmp rd
rde:
        lda chk1
        jsr sbyte
        lda chk2
        jsr sbyte
        jmp main
rx:     GET
        sta (ptr),y
        clc
        adc chk1
        sta chk1
        adc chk2
        sta chk2
        iny
        beq rxp
        jmp rx
rxp:
        inc ptr+1
        dec cnt
        beq rxe
        jmp rx
rxe:
        stz stat
        jsr gbyte
        cmp chk1
        beq c1
        dec stat
c1:     jsr gbyte
        cmp chk2
        beq c2
        dec stat
c2:     lda stat
        beq good
        lda #$F0                ; transfer error
        bra answer
good:   lda hdr
        cmp #2
        beq echo
        jsr store
answer: jsr sbyte
        jmp main
echo:   lda #0
        jsr sbyte
        jsr first
tx:     lda (ptr),y
        jsr sbyte
        iny
        bne tx
        inc ptr+1
        dec cnt
        bne tx
        jmp main
quit:   lda hdr+1
        sta hdrs
        lda hdr+2
        sta hdrs+1
        stz stat
        lda #$A2                ; write the cache to disk
        sta jobs
        cli
        ldx #0
        jsr wait
        sei
        lda stat
        jsr sbyte
w2:     bit port
        bmi w2                  ; ATN released again?
        lda #$10                ; idle state as in the DOS (automatic ATN acknowledge on)
        sta port
        lda #1
        sta ifr
        lda oldie
        beq noie
        lda #$81
        sta ier
noie:   cli
        rts
first:  stz ptr
        lda #3+BUF
        sta ptr+1
        lda hdr+3
        sta cnt
        ldy #0
        rts
store:  lda #$90                ; write blocks
jobn:   sta code                ; job for hdr+3 blocks
        stz stat
        ldx #0
        ldy #0
s1:     lda hdr+1
        sta hdrs,y
        iny
        txa
        clc
        adc hdr+2
        sta hdrs,y
        iny
        lda code
        sta jobs,x
        inx
        cpx hdr+3
        bne s1
        cli
        ldx #0
s2:     jsr wait
        inx
        cpx hdr+3
        bne s2
        sei
        lda stat
        rts
wait:   lda jobs,x
        bmi wait
        cmp #2
        bcc wok
        ldy stat
        bne wok
        sta stat
wok:    rts
gbyte:  ldx #4
g0:     lda port
        bmi g0
        lda port
        lsr
        ror tmp
        stz port
g1:     lda port
        bpl g1
        lda port
        lsr
        ror tmp
        lda #$18
        sta port
        dex
        bne g0
        lda tmp
        rts
sbyte:  sta tmp
        ldx #4
b0:     lda #0
        lsr tmp
        rol
        asl
        sta port
b1:     lda port
        bmi b1
        lda #6
        lsr tmp
        rol
        asl
        sta port
b2:     lda port
        bpl b2
        dex
        bne b0
        lda #$18
        sta port
        rts
