# microcore
MicroCore™ (MCC) v1.0.0 | A custom systems programming language and transpiler for OS development. It compiles .mc to C++, supporting 16/32/64-bit architectures with built-in x86 assembly for direct hardware access.
MicroCore™ Compiler (MCC) v1.0.0
MicroCore™ is a specialized systems programming language and transpiler designed for Operating System development. It allows developers to write high-level code that is transpiled into optimized C++ while maintaining direct control over hardware through built-in x86 assembly wrappers.  
Key Features
Multi-Architecture Support: Compile for 16-bit (Real Mode), 32-bit (Protected Mode), or 64-bit (Long Mode).  
Modern Syntax: Includes modern constructs like module, import, and template.  
Hardware Intrinsics: Built-in functions for CPU control and I/O port communication.  
Source-to-Source: Transpiles .mc source files into .cpp for final compilation with Clang/LLVM.  
🚀 Getting Started
Usage
To compile a MicroCore™ source file, use the following command structure:
./mcc <input.mc> <output.cpp> [16|32|64]
Example for a 64-bit kernel:  
./mcc kernel.mc kernel.cpp 64
Language Syntax & Rules
Keyword Description
module Defines the current namespace/module.
import Imports external drivers or libraries.
loop Creates an optimized infinite loop.
template<T> Supports generic programming and hardware abstraction.
match Advanced pattern matching/switching.
Supported Data Types
MicroCore™ provides explicit bit-width types for predictable memory layouts:  
Integers: uint8_t, uint16_t, uint32_t, uint64_t (and signed versions).
Aliased Types: byte (8-bit), word (16-bit).  
Floats: float, double.  
Boolean: bool (true/false).  
🔌 Hardware Control (Built-ins)
MicroCore™ includes native support for low-level CPU instructions without requiring external assembly files:
Function ASM Equivalent Description
mc_sti() sti Enable Interrupts.
mc_cli() cli Disable Interrupts.
mc_hlt() hlt Halt CPU (Power saving).
mc_nop() nop No Operation.
mc_inb(port) inb %dx, %al Read byte from I/O port.
mc_outb(port, val) outb %al, %dx Write byte to I/O port.
mc_read<T>(addr) volatile T* Read from memory address.
mc_write<T>(addr, v) volatile T* Write to memory address.
 Example Code: Simple VGA Driver
 module vga_driver;

void clear_screen() {
    uintptr_t video_memory = 0xB8000;
    for (uint32_t i = 0; i < 80 * 25; i++) {
        // Write space character with white color
        mc_write<uint16_t>(video_memory + (i * 2), 0x0F20);
    }
}

void main() {
    clear_screen();
    mc_hlt(); // Sleep until next interrupt
}
 Legal
Trademark
MicroCore™ is a trademarked project by the author. All rights to the name and branding are reserved.
License
This project is licensed under the GNU General Public License v3.0 (GPL-3.0). This ensures that the compiler remains open-source and that any derivative works also remain free and open.
