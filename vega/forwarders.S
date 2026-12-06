/* Forwarding thunks (GNU assembler) for the d3d12.dll exports that the proxy does not implement.
   Each thunk saves the argument registers, resolves the export in the system d3d12.dll and
   tail-jumps to it. The forwarding approach follows IMXNOOBX/fz6-proxy (see NOTICE.md). */
.text
.macro FORWARD name, ordinal=0
    .globl \name
    .seh_proc \name
\name:
    subq $0x88, %rsp
    .seh_stackalloc 0x88
    .seh_endprologue
    movq %rcx, 0x20(%rsp)
    movq %rdx, 0x28(%rsp)
    movq %r8,  0x30(%rsp)
    movq %r9,  0x38(%rsp)
    movdqu %xmm0, 0x40(%rsp)
    movdqu %xmm1, 0x50(%rsp)
    movdqu %xmm2, 0x60(%rsp)
    movdqu %xmm3, 0x70(%rsp)
    .if \ordinal
        movl $\ordinal, %ecx
        call GetOriginalProcByOrdinal
    .else
        leaq .Lname\@(%rip), %rcx
        call GetOriginalProcByName
    .endif
    movq 0x20(%rsp), %rcx
    movq 0x28(%rsp), %rdx
    movq 0x30(%rsp), %r8
    movq 0x38(%rsp), %r9
    movdqu 0x40(%rsp), %xmm0
    movdqu 0x50(%rsp), %xmm1
    movdqu 0x60(%rsp), %xmm2
    movdqu 0x70(%rsp), %xmm3
    addq $0x88, %rsp
    jmp *%rax
    .seh_endproc
    .if \ordinal == 0
      .section .rdata,"dr"
.Lname\@:
      .asciz "\name"
      .text
    .endif
.endm

FORWARD D3D12Ordinal99, 99
FORWARD SetAppCompatStringPointer
FORWARD D3D12GetDebugInterface
FORWARD D3D12CoreCreateLayeredDevice
FORWARD D3D12CoreGetLayeredDeviceSize
FORWARD D3D12CoreRegisterLayers
FORWARD D3D12CreateRootSignatureDeserializer
FORWARD D3D12CreateVersionedRootSignatureDeserializer
FORWARD D3D12DeviceRemovedExtendedData
FORWARD D3D12EnableExperimentalFeatures
FORWARD D3D12PIXEventsReplaceBlock
FORWARD D3D12PIXGetThreadInfo
FORWARD D3D12PIXNotifyWakeFromFenceSignal
FORWARD D3D12PIXReportCounter
FORWARD D3D12SerializeRootSignature
FORWARD D3D12SerializeVersionedRootSignature
FORWARD GetBehaviorValue
