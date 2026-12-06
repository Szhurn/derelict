; palette_x64.asm -- resolve_palette in x86-64 assembly (Windows x64 calling convention)
; rcx = src (uint8_t*), rdx = dst (uint32_t*), r8 = palette (uint32_t*), r9 = count

.code
resolve_palette_asm PROC
	test r9, r9						;guard
	jz done

next_pixel:
	movzx eax, byte ptr [rcx]		;read one byte from src
	mov eax, dword ptr [r8 + rax*4]	;look up palette color
	mov dword ptr [rdx], eax		;write col
	inc rcx							
	add rdx, 4						
	dec r9							
	jnz next_pixel
done:
	ret
resolve_palette_asm ENDP
END
