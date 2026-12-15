#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Small self-contained AVR assembler for the swmcu Arduino Uno demo.

The assembler targets the ATmega328P instruction set used by the demo and a
practical subset of the remaining classic AVR instructions.  It only depends on
the Python standard library, so the tracked firmware can be reproduced without
avr-gcc or avra.

Syntax summary
--------------
  * One statement per line; labels are written ``name:`` (a label may share a
    line with an instruction or directive).
  * Comments start with ``;`` or ``//`` and run to the end of the line.
  * Symbols and labels are byte addresses in program memory (flash), matching
    the convention of GNU as.  ``jmp``/``call``/``rjmp``/``rcall``/``br*``
    operands are byte-address expressions and are converted to word addresses
    automatically.  The current location is available as ``.`` or ``PC``.
  * Numbers: decimal, ``0x`` hex, ``0b`` binary, ``0o`` octal, ``'c'`` chars.
  * Expressions use ``+ - * / % << >> & | ^ ~`` and parentheses, plus
    ``lo8(x)``/``hi8(x)`` (aliases ``low``/``high``) and ``byte2``/``byte3``.
  * Directives: ``.equ``/``.set``, ``.org``, ``.byte``, ``.word``, ``.ascii``,
    ``.asciz``/``.string``, ``.zero``/``.space``, ``.align``.  Metadata
    directives such as ``.global``, ``.type``, ``.size`` and ``.section`` are
    accepted and ignored.
  * I/O register names (PINB, DDRB, PORTB, ..., UCSR0A, ADCL, ADCSRA, ...)
    resolve to their data-space address for ``lds``/``sts`` and to their I/O
    address for ``in``/``out``/``sbi``/``cbi``/``sbic``/``sbis``.

Output is Intel HEX (record types 00, 01 and, if needed, 04), written with a
fixed layout so re-running the assembler produces identical bytes.
"""

from __future__ import annotations

import argparse
import re
import sys
import zlib
from dataclasses import dataclass
from typing import Dict, List, Optional, Sequence, Tuple


# ---------------------------------------------------------------------------
# ATmega328P register names (data-space addresses)
# ---------------------------------------------------------------------------

# A named register is usable with IN/OUT when data_address <= 0x5F, because the
# I/O address is data_address - 0x20 and IN/OUT can only reach I/O 0x00-0x3F.
REGISTER_DATA_ADDRESSES: Dict[str, int] = {
    # GPIO (standard I/O)
    "PINB": 0x23, "DDRB": 0x24, "PORTB": 0x25,
    "PINC": 0x26, "DDRC": 0x27, "PORTC": 0x28,
    "PIND": 0x29, "DDRD": 0x2A, "PORTD": 0x2B,
    # Timer/interrupt/EEPROM/SPI/analog comparator control (standard I/O)
    "TIFR0": 0x35, "TIFR1": 0x36, "TIFR2": 0x37,
    "PCIFR": 0x3B, "EIFR": 0x3C, "EIMSK": 0x3D, "GPIOR0": 0x3E, "EECR": 0x3F,
    "EEDR": 0x40, "EEARL": 0x41, "EEARH": 0x42, "GTCCR": 0x43,
    "TCCR0A": 0x44, "TCCR0B": 0x45, "TCNT0": 0x46, "OCR0A": 0x47, "OCR0B": 0x48,
    "GPIOR1": 0x4A, "GPIOR2": 0x4B, "SPCR": 0x4C, "SPSR": 0x4D, "SPDR": 0x4E,
    "ACSR": 0x50, "SMCR": 0x53, "MCUSR": 0x54, "MCUCR": 0x55, "SPMCSR": 0x57,
    "RAMPZ": 0x5B, "EIND": 0x5C, "SPL": 0x5D, "SPH": 0x5E, "SREG": 0x5F,
    # Extended I/O (LDS/STS only)
    "WDTCSR": 0x60, "CLKPR": 0x61, "PRR": 0x64, "OSCCAL": 0x66,
    "PCICR": 0x68, "EICRA": 0x69, "PCMSK0": 0x6B, "PCMSK1": 0x6C, "PCMSK2": 0x6D,
    "TIMSK0": 0x6E, "TIMSK1": 0x6F, "TIMSK2": 0x70,
    "ADCL": 0x78, "ADCH": 0x79, "ADCSRA": 0x7A, "ADCSRB": 0x7B, "ADMUX": 0x7C,
    "DIDR0": 0x7E, "DIDR1": 0x7F,
    "TCCR1A": 0x80, "TCCR1B": 0x81, "TCCR1C": 0x82, "TCNT1L": 0x84, "TCNT1H": 0x85,
    "ICR1L": 0x86, "ICR1H": 0x87, "OCR1AL": 0x88, "OCR1AH": 0x89,
    "OCR1BL": 0x8A, "OCR1BH": 0x8B,
    "TCCR2A": 0xB0, "TCCR2B": 0xB1, "TCNT2": 0xB2, "OCR2A": 0xB3, "OCR2B": 0xB4,
    "ASSR": 0xB6, "TWBR": 0xB8, "TWSR": 0xB9, "TWAR": 0xBA, "TWDR": 0xBB,
    "TWCR": 0xBC, "TWAMR": 0xBD,
    "UCSR0A": 0xC0, "UCSR0B": 0xC1, "UCSR0C": 0xC2,
    "UBRR0L": 0xC4, "UBRR0H": 0xC5, "UDR0": 0xC6,
}

FLAG_BITS: Dict[str, int] = {
    "C": 0, "Z": 1, "N": 2, "V": 3, "S": 4, "H": 5, "T": 6, "I": 7,
}

FLAG_SET_ALIASES = {
    "sec": 0, "sez": 1, "sen": 2, "sev": 3, "ses": 4, "seh": 5, "set": 6, "sei": 7,
}
FLAG_CLEAR_ALIASES = {
    "clc": 0, "clz": 1, "cln": 2, "clv": 3, "cls": 4, "clh": 5, "clt": 6, "cli": 7,
}

BRANCH_ALIASES = {
    "breq": ("brbs", 1),
    "brne": ("brbc", 1),
    "brcs": ("brbs", 0),
    "brlo": ("brbs", 0),
    "brcc": ("brbc", 0),
    "brsh": ("brbc", 0),
    "brmi": ("brbs", 2),
    "brpl": ("brbc", 2),
    "brvs": ("brbs", 3),
    "brvc": ("brbc", 3),
    "brge": ("brbc", 4),
    "brlt": ("brbs", 4),
    "brhs": ("brbs", 5),
    "brhc": ("brbc", 5),
    "brts": ("brbs", 6),
    "brtc": ("brbc", 6),
    "brie": ("brbs", 7),
    "brid": ("brbc", 7),
}

TWO_WORD_INSTRUCTIONS = {"jmp", "call", "lds", "sts"}

ZERO_OPERAND_MNEMONICS = {
    "nop", "sleep", "wdr", "break", "ret", "reti", "ijmp", "eijmp", "icall", "eicall",
}

# Mnemonics accepted by the assembler.  Used to catch typos in pass 1.
KNOWN_MNEMONICS = {
    "nop", "sleep", "wdr", "break", "ret", "reti", "ijmp", "eijmp", "icall", "eicall",
    "jmp", "call", "rjmp", "rcall", "brbs", "brbc",
    "ldi", "mov", "movw", "add", "adc", "sub", "sbc", "and", "or", "eor",
    "com", "neg", "inc", "dec", "cp", "cpc", "cpi", "cpse", "mul",
    "andi", "ori", "subi", "sbci", "muls", "mulsu", "fmul", "fmuls", "fmulsu",
    "lsl", "lsr", "asr", "rol", "ror", "swap", "bst", "bld",
    "sbrc", "sbrs", "sbic", "sbis", "sbi", "cbi", "in", "out",
    "lds", "sts", "ld", "ldd", "st", "std", "lpm", "elpm", "push", "pop",
    "adiw", "sbiw", "bset", "bclr", "tst", "clr", "ser", "sbr", "cbr",
}
KNOWN_MNEMONICS |= set(FLAG_SET_ALIASES) | set(FLAG_CLEAR_ALIASES) | set(BRANCH_ALIASES)


# ---------------------------------------------------------------------------
# Errors and source records
# ---------------------------------------------------------------------------

class AsmError(Exception):
    def __init__(self, message: str, filename: str = "", line: int = 0):
        self.message = message
        self.filename = filename
        self.line = line
        super().__init__(str(self))

    def __str__(self) -> str:
        if self.filename:
            return f"{self.filename}:{self.line}: error: {self.message}"
        return f"error: {self.message}"


@dataclass
class Statement:
    filename: str
    line: int
    text: str


@dataclass
class Item:
    """A pass-2 emission record."""

    kind: str  # 'instr', 'bytes', 'words', 'zero', 'org', 'align'
    filename: str
    line: int
    text: str
    pc: int
    mnemonic: str = ""
    operands: List[str] = None  # type: ignore[assignment]
    args: List[str] = None  # type: ignore[assignment]
    raw: bytes = b""
    size: int = 0  # bytes emitted for this item


# ---------------------------------------------------------------------------
# Expressions
# ---------------------------------------------------------------------------

_TOKEN_RE = re.compile(
    r"""
      (?P<space>\s+)
    | (?P<hex>0[xX][0-9a-fA-F]+)
    | (?P<bin>0[bB][01]+)
    | (?P<oct>0[oO][0-7]+)
    | (?P<dec>[0-9]+)
    | (?P<chr>'(?:\\.|[^'\\])')
    | (?P<ident>[A-Za-z_.][A-Za-z0-9_.]*)
    | (?P<op><<|>>|[-+*/%&|^~()])
    """,
    re.VERBOSE,
)

_ESCAPES = {
    "n": 0x0A, "r": 0x0D, "t": 0x09, "0": 0x00, "\\": 0x5C,
    "'": 0x27, '"': 0x22, "a": 0x07, "b": 0x08, "f": 0x0C, "v": 0x0B,
}


def unescape_char(body: str) -> int:
    if len(body) == 1:
        return ord(body)
    if body.startswith("\\") and len(body) == 2:
        if body[1] in _ESCAPES:
            return _ESCAPES[body[1]]
        if body[1] == "x":
            raise ValueError("incomplete \\x escape")
        return ord(body[1])
    if body.startswith("\\x") and len(body) > 2:
        return int(body[2:], 16)
    raise ValueError(f"invalid character literal {body!r}")


def unescape_string(text: str) -> bytes:
    out = bytearray()
    i = 0
    while i < len(text):
        c = text[i]
        if c != "\\":
            out.extend(c.encode("utf-8"))
            i += 1
            continue
        i += 1
        if i >= len(text):
            raise ValueError("trailing backslash in string")
        e = text[i]
        if e in _ESCAPES:
            out.append(_ESCAPES[e])
            i += 1
        elif e == "x":
            if i + 2 >= len(text):
                raise ValueError("incomplete \\x escape in string")
            out.append(int(text[i + 1:i + 3], 16))
            i += 3
        else:
            out.extend(e.encode("utf-8"))
            i += 1
    return bytes(out)


class ExprParser:
    def __init__(self, tokens: List[Tuple[str, str]], symbols: Dict[str, int], pc: int,
                 filename: str, line: int):
        self.tokens = tokens
        self.pos = 0
        self.symbols = symbols
        self.pc = pc
        self.filename = filename
        self.line = line

    def error(self, message: str) -> AsmError:
        return AsmError(message, self.filename, self.line)

    def peek(self) -> Optional[Tuple[str, str]]:
        return self.tokens[self.pos] if self.pos < len(self.tokens) else None

    def take(self) -> Tuple[str, str]:
        tok = self.peek()
        if tok is None:
            raise self.error("unexpected end of expression")
        self.pos += 1
        return tok

    def parse(self) -> int:
        value = self.parse_or()
        if self.peek() is not None:
            raise self.error(f"unexpected token {self.peek()[1]!r} in expression")
        return value

    def parse_or(self) -> int:
        value = self.parse_xor()
        while self.peek() == ("op", "|"):
            self.take()
            value |= self.parse_xor()
        return value

    def parse_xor(self) -> int:
        value = self.parse_and()
        while self.peek() == ("op", "^"):
            self.take()
            value ^= self.parse_and()
        return value

    def parse_and(self) -> int:
        value = self.parse_shift()
        while self.peek() == ("op", "&"):
            self.take()
            value &= self.parse_shift()
        return value

    def parse_shift(self) -> int:
        value = self.parse_add()
        while self.peek() in (("op", "<<"), ("op", ">>")):
            op = self.take()[1]
            rhs = self.parse_add()
            if rhs < 0 or rhs > 63:
                raise self.error(f"invalid shift count {rhs}")
            value = (value << rhs) if op == "<<" else (value >> rhs)
        return value

    def parse_add(self) -> int:
        value = self.parse_mul()
        while self.peek() in (("op", "+"), ("op", "-")):
            op = self.take()[1]
            rhs = self.parse_mul()
            value = value + rhs if op == "+" else value - rhs
        return value

    def parse_mul(self) -> int:
        value = self.parse_unary()
        while self.peek() in (("op", "*"), ("op", "/"), ("op", "%")):
            op = self.take()[1]
            rhs = self.parse_unary()
            if op == "*":
                value *= rhs
            else:
                if rhs == 0:
                    raise self.error("division by zero in expression")
                quotient = abs(value) // abs(rhs)
                if (value < 0) != (rhs < 0):
                    quotient = -quotient
                if op == "/":
                    value = quotient
                else:
                    value = value % rhs
        return value

    def parse_unary(self) -> int:
        tok = self.peek()
        if tok in (("op", "+"), ("op", "-"), ("op", "~")):
            op = self.take()[1]
            value = self.parse_unary()
            if op == "+":
                return value
            if op == "-":
                return -value
            return ~value
        return self.parse_primary()

    def parse_primary(self) -> int:
        kind, text = self.take()
        if kind in ("hex", "bin", "oct", "dec"):
            return int(text, 0)
        if kind == "chr":
            try:
                return unescape_char(text[1:-1])
            except ValueError as exc:
                raise self.error(str(exc)) from exc
        if kind == "op" and text == "(":
            value = self.parse_or()
            if self.take() != ("op", ")"):
                raise self.error("missing ')' in expression")
            return value
        if kind == "ident":
            if text == "." or text.upper() == "PC":
                return self.pc
            if self.peek() == ("op", "("):
                self.take()
                arg = self.parse_or()
                if self.take() != ("op", ")"):
                    raise self.error("missing ')' after function argument")
                return self.apply_function(text, arg)
            if text in self.symbols:
                return self.symbols[text]
            raise self.error(f"undefined symbol '{text}'")
        raise self.error(f"unexpected token {text!r} in expression")

    def apply_function(self, name: str, arg: int) -> int:
        low = name.lower()
        if low in ("lo8", "low"):
            return arg & 0xFF
        if low in ("hi8", "high"):
            return (arg >> 8) & 0xFF
        if low == "byte2":
            return (arg >> 16) & 0xFF
        if low == "byte3":
            return (arg >> 24) & 0xFF
        raise self.error(f"unknown function '{name}'")


def tokenize_expression(text: str, filename: str, line: int) -> List[Tuple[str, str]]:
    tokens: List[Tuple[str, str]] = []
    pos = 0
    while pos < len(text):
        match = _TOKEN_RE.match(text, pos)
        if match is None:
            raise AsmError(f"invalid character {text[pos]!r} in expression", filename, line)
        pos = match.end()
        kind = match.lastgroup
        if kind == "space":
            continue
        if kind == "ident" and match.group(0).upper() in REGISTER_DATA_ADDRESSES:
            # Allow bare I/O register names inside expressions as data addresses.
            tokens.append(("num", str(REGISTER_DATA_ADDRESSES[match.group(0).upper()])))
            continue
        tokens.append((kind or "", match.group(0)))
    return tokens


def eval_expression(text: str, symbols: Dict[str, int], pc: int, filename: str, line: int) -> int:
    tokens = tokenize_expression(text, filename, line)
    if not tokens:
        raise AsmError("empty expression", filename, line)
    return ExprParser(tokens, symbols, pc, filename, line).parse()


# ---------------------------------------------------------------------------
# Parsing helpers
# ---------------------------------------------------------------------------

def strip_comment(text: str) -> str:
    """Remove ';' and '//' comments while respecting strings and char literals."""
    out: List[str] = []
    i = 0
    quote: Optional[str] = None
    while i < len(text):
        c = text[i]
        if quote is not None:
            out.append(c)
            if c == "\\" and i + 1 < len(text):
                out.append(text[i + 1])
                i += 2
                continue
            if c == quote:
                quote = None
            i += 1
            continue
        if c in ('"', "'"):
            quote = c
            out.append(c)
            i += 1
            continue
        if c == ";":
            break
        if c == "/" and i + 1 < len(text) and text[i + 1] == "/":
            break
        out.append(c)
        i += 1
    return "".join(out)


def split_operands(text: str, filename: str, line: int) -> List[str]:
    text = text.strip()
    if not text:
        return []
    operands: List[str] = []
    depth = 0
    quote: Optional[str] = None
    current: List[str] = []
    i = 0
    while i < len(text):
        c = text[i]
        if quote is not None:
            current.append(c)
            if c == "\\" and i + 1 < len(text):
                current.append(text[i + 1])
                i += 2
                continue
            if c == quote:
                quote = None
            i += 1
            continue
        if c in ('"', "'"):
            quote = c
            current.append(c)
            i += 1
            continue
        if c == "(":
            depth += 1
            current.append(c)
            i += 1
            continue
        if c == ")":
            depth -= 1
            if depth < 0:
                raise AsmError("unbalanced ')' in operands", filename, line)
            current.append(c)
            i += 1
            continue
        if c == "," and depth == 0:
            operands.append("".join(current).strip())
            current = []
            i += 1
            continue
        current.append(c)
        i += 1
    if depth != 0:
        raise AsmError("unbalanced '(' in operands", filename, line)
    operands.append("".join(current).strip())
    if any(op == "" for op in operands):
        raise AsmError("empty operand", filename, line)
    return operands


def parse_register(text: str, filename: str, line: int) -> int:
    s = text.strip()
    m = re.fullmatch(r"[rR](\d+)", s)
    if m:
        value = int(m.group(1))
        if 0 <= value <= 31:
            return value
        raise AsmError(f"register r{value} out of range 0..31", filename, line)
    aliases = {
        "XL": 26, "XH": 27, "YL": 28, "YH": 29, "ZL": 30, "ZH": 31,
    }
    if s.upper() in aliases:
        return aliases[s.upper()]
    raise AsmError(f"expected a register, got '{text}'", filename, line)


def parse_immediate(text: str, symbols: Dict[str, int], pc: int, filename: str, line: int,
                    low: int = 0, high: int = 255) -> int:
    value = eval_expression(text, symbols, pc, filename, line)
    if value < low or value > high:
        raise AsmError(f"value {value} out of range {low}..{high}", filename, line)
    return value


def resolve_io_operand(text: str, symbols: Dict[str, int], pc: int, filename: str, line: int,
                       max_io: int) -> int:
    """Resolve an IN/OUT/SBI/CBI/SBIC/SBIS operand to an I/O address 0..max_io."""
    s = text.strip()
    upper = s.upper()
    if upper in REGISTER_DATA_ADDRESSES:
        data = REGISTER_DATA_ADDRESSES[upper]
        io_addr = data - 0x20
        if io_addr < 0 or io_addr > 0x3F:
            raise AsmError(f"register {upper} is not reachable by IN/OUT (data 0x{data:02X}); "
                           f"use LDS/STS", filename, line)
        if io_addr > max_io:
            raise AsmError(f"register {upper} (I/O 0x{io_addr:02X}) is outside the accessible "
                           f"I/O range 0x00..0x{max_io:02X}", filename, line)
        return io_addr
    value = eval_expression(s, symbols, pc, filename, line)
    if value < 0 or value > max_io:
        raise AsmError(f"I/O address {value} out of range 0..{max_io}", filename, line)
    return value


def resolve_data_operand(text: str, symbols: Dict[str, int], pc: int, filename: str, line: int,
                         low: int = 0, high: int = 0xFFFF) -> int:
    """Resolve a LDS/STS address; named registers use their data-space address."""
    s = text.strip()
    upper = s.upper()
    if upper in REGISTER_DATA_ADDRESSES:
        return REGISTER_DATA_ADDRESSES[upper]
    value = eval_expression(s, symbols, pc, filename, line)
    if value < low or value > high:
        raise AsmError(f"data address {value} out of range 0x{low:X}..0x{high:X}", filename, line)
    return value


def resolve_flag_bit(text: str, symbols: Dict[str, int], pc: int, filename: str, line: int) -> int:
    s = text.strip().upper()
    if s in FLAG_BITS:
        return FLAG_BITS[s]
    value = eval_expression(text, symbols, pc, filename, line)
    if value < 0 or value > 7:
        raise AsmError(f"flag bit {value} out of range 0..7", filename, line)
    return value


# ---------------------------------------------------------------------------
# Instruction encoders
# ---------------------------------------------------------------------------

def enc_reg_reg(base: int, d: int, r: int) -> int:
    return base | ((d & 0x1F) << 4) | (r & 0x0F) | ((r & 0x10) << 5)


def enc_imm(base: int, d: int, k: int) -> int:
    if not (16 <= d <= 31):
        raise ValueError("immediate instruction requires r16..r31")
    return base | ((k & 0xF0) << 4) | ((d - 16) << 4) | (k & 0x0F)


def enc_ldd(base: int, d: int, q: int) -> int:
    return base | ((d & 0x1F) << 4) | ((q & 0x20) << 8) | ((q & 0x18) << 7) | (q & 0x07)


def enc_in(d: int, a: int) -> int:
    return 0xB000 | ((a & 0x30) << 5) | ((d & 0x1F) << 4) | (a & 0x0F)


def enc_out(a: int, r: int) -> int:
    return 0xB800 | ((a & 0x30) << 5) | ((r & 0x1F) << 4) | (a & 0x0F)


def enc_branch(base: int, s: int, offset: int) -> int:
    if not (-64 <= offset <= 63):
        raise ValueError(f"branch offset {offset} out of range -64..63")
    return base | ((offset & 0x7F) << 3) | (s & 0x07)


def enc_jump(base: int, target_word: int) -> Tuple[int, int]:
    if not (0 <= target_word <= 0x3FFFFF):
        raise ValueError(f"jump target word 0x{target_word:X} out of 22-bit range")
    w0 = base | (target_word & 1) | (((target_word >> 17) & 0x0F) << 4) | (((target_word >> 21) & 1) << 8)
    w1 = target_word & 0xFFFF
    return w0, w1


def is_instruction_mnemonic(mnemonic: str) -> bool:
    return mnemonic.lower() in KNOWN_MNEMONICS


def instruction_size(mnemonic: str) -> int:
    """Size in bytes (2 for 32-bit instructions, 4 for JMP/CALL/LDS/STS)."""
    return 4 if mnemonic.lower() in TWO_WORD_INSTRUCTIONS else 2


def parse_memory_operand(text: str) -> Tuple[str, str, Optional[str]]:
    """Split a pointer operand into (base, sign, displacement).

    Returns base in {'X','Y','Z'}, sign in {'', '+', '-'} and displacement text
    or None.  Examples: 'X' -> ('X','',None); 'X+' -> ('X','+',None);
    '-Y' -> ('Y','-',None); 'Y+16' -> ('Y','+','16').
    """
    s = text.replace(" ", "").replace("\t", "")
    m = re.fullmatch(r"(-?)([XYZ])(?:([+-])(.*))?", s)
    if not m:
        raise ValueError(f"invalid pointer operand '{text}'")
    pre_sign, base, post_sign, disp = m.groups()
    if pre_sign == "-":
        if post_sign is not None:
            raise ValueError(f"invalid pointer operand '{text}'")
        return base, "-", None
    if post_sign is None:
        return base, "", None
    if post_sign == "-":
        raise ValueError(f"invalid pointer operand '{text}'")
    if disp == "":
        return base, "+", None
    return base, "+", disp


def encode_instruction(mnemonic: str, operands: List[str], symbols: Dict[str, int], pc: int,
                       filename: str, line: int) -> bytes:
    """Encode one instruction at byte address pc."""
    mn = mnemonic.lower()

    def need(count: int) -> None:
        if len(operands) != count:
            raise AsmError(f"'{mn}' expects {count} operand(s), got {len(operands)}", filename, line)

    def reg(i: int) -> int:
        return parse_register(operands[i], filename, line)

    def value(i: int, low: int = -0x80000000, high: int = 0x7FFFFFFF) -> int:
        v = eval_expression(operands[i], symbols, pc, filename, line)
        if v < low or v > high:
            raise AsmError(f"operand '{operands[i]}' evaluates to {v}, out of range {low}..{high}",
                           filename, line)
        return v

    def emit_word(word: int) -> bytes:
        return bytes((word & 0xFF, (word >> 8) & 0xFF))

    def emit_words(words: Sequence[int]) -> bytes:
        out = bytearray()
        for w in words:
            out.extend(emit_word(w))
        return bytes(out)

    def target_word(i: int) -> Tuple[int, int]:
        """Return (target_byte, target_word) for a control-transfer operand."""
        target_pc = value(i, 0, 0x3FFFFF * 2)
        if target_pc & 1:
            raise AsmError(f"branch/jump target 0x{target_pc:X} is not word aligned", filename, line)
        return target_pc, target_pc // 2

    # --- aliases ---------------------------------------------------------
    if mn in FLAG_SET_ALIASES:
        need(0)
        return emit_word(0x9408 | (FLAG_SET_ALIASES[mn] << 4))
    if mn in FLAG_CLEAR_ALIASES:
        need(0)
        return emit_word(0x9488 | (FLAG_CLEAR_ALIASES[mn] << 4))
    if mn in BRANCH_ALIASES:
        base_name, bit = BRANCH_ALIASES[mn]
        need(1)
        _, tw = target_word(0)
        offset = tw - (pc // 2 + 1)
        if not (-64 <= offset <= 63):
            raise AsmError(f"branch target out of range (word offset {offset})", filename, line)
        return emit_word(enc_branch(0xF000 if base_name == "brbs" else 0xF400, bit, offset))
    if mn == "tst":
        need(1)
        d = reg(0)
        return emit_word(enc_reg_reg(0x2000, d, d))
    if mn == "clr":
        need(1)
        d = reg(0)
        return emit_word(enc_reg_reg(0x2400, d, d))
    if mn == "lsl":
        need(1)
        d = reg(0)
        return emit_word(enc_reg_reg(0x0C00, d, d))
    if mn == "rol":
        need(1)
        d = reg(0)
        return emit_word(enc_reg_reg(0x1C00, d, d))
    if mn == "ser":
        need(1)
        d = reg(0)
        if not (16 <= d <= 31):
            raise AsmError("ser requires r16..r31", filename, line)
        return emit_word(enc_imm(0xE000, d, 0xFF))
    if mn == "sbr":
        need(2)
        d = reg(0)
        if not (16 <= d <= 31):
            raise AsmError("sbr requires r16..r31", filename, line)
        return emit_word(enc_imm(0x6000, d, parse_immediate(operands[1], symbols, pc, filename, line)))
    if mn == "cbr":
        need(2)
        d = reg(0)
        if not (16 <= d <= 31):
            raise AsmError("cbr requires r16..r31", filename, line)
        k = parse_immediate(operands[1], symbols, pc, filename, line)
        return emit_word(enc_imm(0x7000, d, (~k) & 0xFF))

    # --- zero-operand instructions --------------------------------------
    if mn in ZERO_OPERAND_MNEMONICS:
        need(0)
        table = {
            "nop": 0x0000, "sleep": 0x9588, "wdr": 0x95A8, "break": 0x9598,
            "ret": 0x9508, "reti": 0x9518, "ijmp": 0x9409, "eijmp": 0x9419,
            "icall": 0x9509, "eicall": 0x9519,
        }
        return emit_word(table[mn])

    # --- jumps, calls, branches -----------------------------------------
    if mn == "jmp" or mn == "call":
        need(1)
        _, tw = target_word(0)
        base = 0x940C if mn == "jmp" else 0x940E
        try:
            return emit_words(enc_jump(base, tw))
        except ValueError as exc:
            raise AsmError(str(exc), filename, line) from exc
    if mn == "rjmp" or mn == "rcall":
        need(1)
        _, tw = target_word(0)
        offset = tw - (pc // 2 + 1)
        if not (-2048 <= offset <= 2047):
            raise AsmError(f"relative jump target out of range (word offset {offset})", filename, line)
        base = 0xC000 if mn == "rjmp" else 0xD000
        return emit_word(base | (offset & 0xFFF))
    if mn in ("brbs", "brbc"):
        need(2)
        bit = resolve_flag_bit(operands[0], symbols, pc, filename, line)
        _, tw = target_word(1)
        offset = tw - (pc // 2 + 1)
        if not (-64 <= offset <= 63):
            raise AsmError(f"branch target out of range (word offset {offset})", filename, line)
        return emit_word(enc_branch(0xF000 if mn == "brbs" else 0xF400, bit, offset))

    # --- data transfer --------------------------------------------------
    if mn == "ldi":
        need(2)
        d = reg(0)
        if not (16 <= d <= 31):
            raise AsmError("ldi requires r16..r31", filename, line)
        k = parse_immediate(operands[1], symbols, pc, filename, line)
        return emit_word(enc_imm(0xE000, d, k))
    if mn in ("andi", "ori", "subi", "sbci", "cpi"):
        need(2)
        d = reg(0)
        if not (16 <= d <= 31):
            raise AsmError(f"{mn} requires r16..r31", filename, line)
        k = parse_immediate(operands[1], symbols, pc, filename, line)
        base = {"andi": 0x7000, "ori": 0x6000, "subi": 0x5000, "sbci": 0x4000, "cpi": 0x3000}[mn]
        return emit_word(enc_imm(base, d, k))
    if mn == "mov":
        need(2)
        return emit_word(enc_reg_reg(0x2C00, reg(0), reg(1)))
    if mn == "movw":
        need(2)
        d = reg(0)
        r = reg(1)
        if d % 2 or r % 2:
            raise AsmError("movw requires even register numbers", filename, line)
        return emit_word(0x0100 | ((d // 2) << 4) | (r // 2))

    two_reg_ops = {
        "add": 0x0C00, "adc": 0x1C00, "sub": 0x1800, "sbc": 0x0800,
        "and": 0x2000, "or": 0x2800, "eor": 0x2400,
        "cp": 0x1400, "cpc": 0x0400, "cpse": 0x1000, "mul": 0x9C00,
    }
    if mn in two_reg_ops:
        need(2)
        return emit_word(enc_reg_reg(two_reg_ops[mn], reg(0), reg(1)))

    if mn in ("muls", "mulsu", "fmul", "fmuls", "fmulsu"):
        need(2)
        d = reg(0)
        r = reg(1)
        hi = 31 if mn == "muls" else 23
        if not (16 <= d <= hi and 16 <= r <= hi):
            raise AsmError(f"{mn} requires r16..r{hi}", filename, line)
        base = {"muls": 0x0200, "mulsu": 0x0300, "fmul": 0x0308,
                "fmuls": 0x0380, "fmulsu": 0x0388}[mn]
        return emit_word(base | ((d - 16) << 4) | (r - 16))

    one_reg_ops = {
        "com": 0x9400, "neg": 0x9401, "swap": 0x9402, "inc": 0x9403,
        "asr": 0x9405, "lsr": 0x9406, "ror": 0x9407, "dec": 0x940A,
    }
    if mn in one_reg_ops:
        need(1)
        return emit_word(one_reg_ops[mn] | (reg(0) << 4))

    if mn in ("push", "pop"):
        need(1)
        return emit_word((0x920F if mn == "push" else 0x900F) | (reg(0) << 4))

    if mn in ("in", "out"):
        need(2)
        if mn == "in":
            d = reg(0)
            a = resolve_io_operand(operands[1], symbols, pc, filename, line, 0x3F)
            return emit_word(enc_in(d, a))
        a = resolve_io_operand(operands[0], symbols, pc, filename, line, 0x3F)
        r = reg(1)
        return emit_word(enc_out(a, r))

    if mn in ("sbi", "cbi", "sbic", "sbis"):
        need(2)
        a = resolve_io_operand(operands[0], symbols, pc, filename, line, 0x1F)
        b = parse_immediate(operands[1], symbols, pc, filename, line, 0, 7)
        base = {"cbi": 0x9800, "sbic": 0x9900, "sbi": 0x9A00, "sbis": 0x9B00}[mn]
        return emit_word(base | (a << 3) | b)

    if mn in ("bst", "bld", "sbrc", "sbrs"):
        need(2)
        d = reg(0)
        b = parse_immediate(operands[1], symbols, pc, filename, line, 0, 7)
        base = {"bld": 0xF800, "bst": 0xFA00, "sbrc": 0xFC00, "sbrs": 0xFE00}[mn]
        return emit_word(base | (d << 4) | b)

    if mn == "bset" or mn == "bclr":
        need(1)
        bit = resolve_flag_bit(operands[0], symbols, pc, filename, line)
        return emit_word((0x9408 if mn == "bset" else 0x9488) | (bit << 4))

    if mn == "lds":
        need(2)
        d = reg(0)
        addr = resolve_data_operand(operands[1], symbols, pc, filename, line)
        return emit_words((0x9000 | (d << 4), addr))
    if mn == "sts":
        need(2)
        addr = resolve_data_operand(operands[0], symbols, pc, filename, line)
        r = reg(1)
        return emit_words((0x9200 | (r << 4), addr))

    if mn in ("adiw", "sbiw"):
        need(2)
        d = reg(0)
        if d not in (24, 26, 28, 30):
            raise AsmError(f"{mn} requires r24, r26, r28 or r30", filename, line)
        k = parse_immediate(operands[1], symbols, pc, filename, line, 0, 63)
        base = 0x9600 if mn == "adiw" else 0x9700
        return emit_word(base | (((k >> 4) & 0x03) << 6) | (((d - 24) // 2) << 4) | (k & 0x0F))

    if mn == "lpm" or mn == "elpm":
        if len(operands) == 0:
            return emit_word(0x95C8 if mn == "lpm" else 0x95D8)
        need(2)
        d = reg(0)
        ptr = operands[1].replace(" ", "").upper()
        if ptr not in ("Z", "Z+"):
            raise AsmError(f"{mn} pointer must be Z or Z+", filename, line)
        base = {"lpm": 0x9004, "elpm": 0x9006}[mn]
        return emit_word(base | (d << 4) | (1 if ptr == "Z+" else 0))

    if mn in ("ld", "ldd", "st", "std"):
        require_disp = mn in ("ldd", "std")
        if mn in ("ld", "ldd"):
            need(2)
            if require_disp and operands[1].strip().replace(" ", "").upper() in ("X", "X+", "-X", "Y", "Y+", "-Y", "Z", "Z+", "-Z"):
                raise AsmError("ldd requires a Y+q or Z+q displacement operand", filename, line)
            d = reg(0)
            try:
                base, sign, disp = parse_memory_operand(operands[1])
            except ValueError as exc:
                raise AsmError(str(exc), filename, line) from exc
            if base == "X":
                if disp is not None:
                    raise AsmError("X pointer does not support a displacement", filename, line)
                code = {"": 0x900C, "+": 0x900D, "-": 0x900E}[sign]
                return emit_word(code | (d << 4))
            if disp is not None:
                q = parse_immediate(disp, symbols, pc, filename, line, 0, 63)
                if sign != "+":
                    raise AsmError("displacement must use '+'", filename, line)
                return emit_word(enc_ldd(0x8008 if base == "Y" else 0x8000, d, q))
            if sign == "+":
                return emit_word((0x9009 if base == "Y" else 0x9001) | (d << 4))
            if sign == "-":
                return emit_word((0x900A if base == "Y" else 0x9002) | (d << 4))
            return emit_word((0x8008 if base == "Y" else 0x8000) | (d << 4))
        need(2)
        if require_disp and operands[0].strip().replace(" ", "").upper() in ("X", "X+", "-X", "Y", "Y+", "-Y", "Z", "Z+", "-Z"):
            raise AsmError("std requires a Y+q or Z+q displacement operand", filename, line)
        r = reg(1)
        try:
            base, sign, disp = parse_memory_operand(operands[0])
        except ValueError as exc:
            raise AsmError(str(exc), filename, line) from exc
        if base == "X":
            if disp is not None:
                raise AsmError("X pointer does not support a displacement", filename, line)
            code = {"": 0x920C, "+": 0x920D, "-": 0x920E}[sign]
            return emit_word(code | (r << 4))
        if disp is not None:
            q = parse_immediate(disp, symbols, pc, filename, line, 0, 63)
            if sign != "+":
                raise AsmError("displacement must use '+'", filename, line)
            return emit_word(enc_ldd(0x8208 if base == "Y" else 0x8200, r, q))
        if sign == "+":
            return emit_word((0x9209 if base == "Y" else 0x9201) | (r << 4))
        if sign == "-":
            return emit_word((0x920A if base == "Y" else 0x9202) | (r << 4))
        return emit_word((0x8208 if base == "Y" else 0x8200) | (r << 4))

    raise AsmError(f"unsupported instruction '{mnemonic}'", filename, line)


# ---------------------------------------------------------------------------
# Assembler
# ---------------------------------------------------------------------------

_LABEL_RE = re.compile(r"^([A-Za-z_.][A-Za-z0-9_.]*)\s*:\s*(.*)$")
_DIRECTIVE_RE = re.compile(r"^\.([A-Za-z_][A-Za-z0-9_]*)\s*(.*)$")
_IGNORED_DIRECTIVES = {"global", "globl", "type", "size", "section", "text", "data", "bss",
                       "file", "ident", "arch", "device", "list", "nolist", "end"}


class Assembler:
    def __init__(self, source_text: str, filename: str):
        self.statements: List[Statement] = []
        for index, raw in enumerate(source_text.splitlines(), start=1):
            self.statements.append(Statement(filename, index, raw))

        self.symbols: Dict[str, int] = {}
        self.items: List[Item] = []
        self.max_pc = 0

    # -- symbol helpers ---------------------------------------------------

    def define_symbol(self, name: str, value: int, filename: str, line: int) -> None:
        if name in self.symbols:
            raise AsmError(f"symbol '{name}' is already defined", filename, line)
        if name.upper() in REGISTER_DATA_ADDRESSES:
            raise AsmError(f"symbol '{name}' conflicts with an I/O register name", filename, line)
        self.symbols[name] = value

    def eval(self, text: str, pc: int, filename: str, line: int) -> int:
        return eval_expression(text, self.symbols, pc, filename, line)

    def eval_immediate(self, text: str, pc: int, filename: str, line: int,
                       low: int = 0, high: int = 0xFFFF) -> int:
        value = self.eval(text, pc, filename, line)
        if value < low or value > high:
            raise AsmError(f"value {value} out of range {low}..{high}", filename, line)
        return value

    # -- pass 1 -------------------------------------------------------------

    def pass1(self) -> None:
        pc = 0
        for stmt in self.statements:
            text = strip_comment(stmt.text).strip()
            if not text:
                continue
            # Labels may precede an instruction or directive on the same line.
            while True:
                match = _LABEL_RE.match(text)
                if not match:
                    break
                label, rest = match.group(1), match.group(2).strip()
                self.define_symbol(label, pc, stmt.filename, stmt.line)
                text = rest
                if not text:
                    break
            if not text:
                continue

            directive = _DIRECTIVE_RE.match(text)
            if directive:
                name = directive.group(1).lower()
                args_text = directive.group(2).strip()
                if name in _IGNORED_DIRECTIVES:
                    continue
                if name in ("equ", "set"):
                    parts = split_operands(args_text, stmt.filename, stmt.line)
                    if len(parts) != 2:
                        raise AsmError(f".{name} expects NAME, value", stmt.filename, stmt.line)
                    if not re.fullmatch(r"[A-Za-z_.][A-Za-z0-9_.]*", parts[0]):
                        raise AsmError(f"invalid symbol name '{parts[0]}'", stmt.filename, stmt.line)
                    value = self.eval(parts[1], pc, stmt.filename, stmt.line)
                    self.define_symbol(parts[0], value, stmt.filename, stmt.line)
                    continue
                if name == "org":
                    value = self.eval(args_text, pc, stmt.filename, stmt.line)
                    if value < 0:
                        raise AsmError(".org address must be non-negative", stmt.filename, stmt.line)
                    pc = value
                    self.items.append(Item("org", stmt.filename, stmt.line, text, pc))
                    continue
                if name == "align":
                    value = self.eval(args_text, pc, stmt.filename, stmt.line)
                    if value <= 0 or (value & (value - 1)) != 0:
                        raise AsmError(".align requires a power-of-two byte boundary", stmt.filename, stmt.line)
                    aligned = (pc + value - 1) // value * value
                    if aligned != pc:
                        self.items.append(Item("align", stmt.filename, stmt.line, text, pc, size=aligned - pc))
                        pc = aligned
                    continue
                if name in ("byte", "word", "ascii", "asciz", "string", "zero", "space"):
                    args = split_operands(args_text, stmt.filename, stmt.line) if args_text else []
                    if name == "byte" or name == "word":
                        if not args:
                            raise AsmError(f".{name} requires at least one value", stmt.filename, stmt.line)
                        size = len(args) * (1 if name == "byte" else 2)
                        self.items.append(Item("bytes" if name == "byte" else "words", stmt.filename,
                                               stmt.line, text, pc, args=args, size=size))
                    elif name in ("ascii", "asciz", "string"):
                        if len(args) != 1:
                            raise AsmError(f".{name} expects one string literal", stmt.filename, stmt.line)
                        literal = args[0]
                        if not (literal.startswith('"') and literal.endswith('"') and len(literal) >= 2):
                            raise AsmError(f".{name} expects a double-quoted string", stmt.filename, stmt.line)
                        try:
                            data = unescape_string(literal[1:-1])
                        except ValueError as exc:
                            raise AsmError(str(exc), stmt.filename, stmt.line) from exc
                        if name in ("asciz", "string"):
                            data = data + b"\x00"
                        self.items.append(Item("bytes", stmt.filename, stmt.line, text, pc, raw=data,
                                               size=len(data)))
                    else:  # zero / space
                        if len(args) != 1:
                            raise AsmError(f".{name} expects a byte count", stmt.filename, stmt.line)
                        count = self.eval(args[0], pc, stmt.filename, stmt.line)
                        if count < 0:
                            raise AsmError(f".{name} count must be non-negative", stmt.filename, stmt.line)
                        self.items.append(Item("zero", stmt.filename, stmt.line, text, pc, size=count))
                    pc += self.items[-1].size
                    self.max_pc = max(self.max_pc, pc)
                    continue
                raise AsmError(f"unknown directive '.{name}'", stmt.filename, stmt.line)

            # Instruction: split mnemonic and operands.
            parts = text.split(None, 1)
            mnemonic = parts[0]
            if not is_instruction_mnemonic(mnemonic):
                raise AsmError(f"unknown instruction '{mnemonic}'", stmt.filename, stmt.line)
            if pc & 1:
                raise AsmError(f"instruction at unaligned byte address 0x{pc:X}", stmt.filename, stmt.line)
            ops_text = parts[1] if len(parts) > 1 else ""
            operands = split_operands(ops_text, stmt.filename, stmt.line)
            size = instruction_size(mnemonic)
            self.items.append(Item("instr", stmt.filename, stmt.line, text, pc, mnemonic=mnemonic,
                                   operands=operands, size=size))
            pc += size
            self.max_pc = max(self.max_pc, pc)

    # -- pass 2 -------------------------------------------------------------

    def pass2(self) -> bytearray:
        out = bytearray()
        for item in self.items:
            if item.kind == "org":
                if item.pc < len(out):
                    raise AsmError(f".org 0x{item.pc:X} moves backwards over emitted data", item.filename, item.line)
                while len(out) < item.pc:
                    out.append(0xFF)
                continue
            if item.kind == "align":
                while len(out) < item.pc + item.size:
                    out.append(0xFF)
                continue
            if item.kind == "zero":
                out.extend(b"\x00" * item.size)
                continue
            if item.kind == "instr":
                try:
                    encoded = encode_instruction(item.mnemonic, item.operands, self.symbols, item.pc,
                                                 item.filename, item.line)
                except AsmError:
                    raise
                except ValueError as exc:
                    raise AsmError(str(exc), item.filename, item.line) from exc
                if len(encoded) != item.size:
                    raise AsmError(f"internal error: '{item.text}' encoded to {len(encoded)} bytes, expected {item.size}",
                                   item.filename, item.line)
                out.extend(encoded)
                continue
            if item.kind == "bytes":
                if item.args is None:
                    out.extend(item.raw)
                else:
                    for arg in item.args:  # type: ignore[union-attr]
                        value = self.eval(arg, item.pc, item.filename, item.line)
                        if value < -128 or value > 255:
                            raise AsmError(f"byte value {value} out of range -128..255", item.filename, item.line)
                        out.append(value & 0xFF)
                continue
            if item.kind == "words":
                for arg in item.args:  # type: ignore[union-attr]
                    value = self.eval(arg, item.pc, item.filename, item.line)
                    if value < -32768 or value > 65535:
                        raise AsmError(f"word value {value} out of range -32768..65535", item.filename, item.line)
                    out.append(value & 0xFF)
                    out.append((value >> 8) & 0xFF)
                continue
            raise AsmError(f"internal error: unknown item kind {item.kind}", item.filename, item.line)
        return out

    def assemble(self) -> bytes:
        self.pass1()
        image = self.pass2()
        return bytes(image)


# ---------------------------------------------------------------------------
# Intel HEX output
# ---------------------------------------------------------------------------

def intel_hex(data: bytes) -> str:
    lines: List[str] = []
    upper = 0
    address = 0

    def record(addr16: int, record_type: int, payload: bytes) -> str:
        count = len(payload)
        fields = bytes((count, (addr16 >> 8) & 0xFF, addr16 & 0xFF, record_type)) + payload
        checksum = (-sum(fields)) & 0xFF
        return ":" + (fields + bytes((checksum,))).hex().upper()

    index = 0
    while index < len(data):
        absolute = index
        upper_now = (absolute >> 16) & 0xFFFF
        if upper_now != upper:
            upper = upper_now
            lines.append(record(0, 0x04, bytes(((upper >> 8) & 0xFF, upper & 0xFF))))
        addr16 = absolute & 0xFFFF
        # Do not cross a 64 KiB boundary within one record.
        chunk = min(16, len(data) - index, 0x10000 - addr16)
        lines.append(record(addr16, 0x00, data[index:index + chunk]))
        index += chunk
    lines.append(":00000001FF")
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# Command line
# ---------------------------------------------------------------------------

def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Assemble AVR source into Intel HEX for the swmcu Uno demo.",
    )
    parser.add_argument("source", help="assembly source file")
    parser.add_argument("-o", "--output", help="output Intel HEX path (default: <source>.hex)")
    parser.add_argument("--bin", help="optional raw binary output path")
    parser.add_argument("--listing", help="optional listing output path")
    parser.add_argument("--quiet", action="store_true", help="suppress the summary line")
    args = parser.parse_args(argv)

    try:
        with open(args.source, "r", encoding="utf-8") as handle:
            source_text = handle.read()
    except OSError as exc:
        print(f"error: cannot read {args.source}: {exc}", file=sys.stderr)
        return 1

    assembler = Assembler(source_text, args.source)
    try:
        image = assembler.assemble()
    except AsmError as exc:
        print(str(exc), file=sys.stderr)
        return 1

    output = args.output or (args.source.rsplit(".", 1)[0] + ".hex")
    hex_text = intel_hex(image)
    try:
        with open(output, "w", encoding="ascii", newline="\n") as handle:
            handle.write(hex_text)
        if args.bin:
            with open(args.bin, "wb") as handle:
                handle.write(image)
        if args.listing:
            with open(args.listing, "w", encoding="utf-8", newline="\n") as handle:
                handle.write(format_listing(assembler))
    except OSError as exc:
        print(f"error: cannot write output: {exc}", file=sys.stderr)
        return 1

    crc = zlib.crc32(image) & 0xFFFFFFFF
    if not args.quiet:
        print(f"assembled {args.source}: {len(image)} bytes ({len(image) // 2} words), "
              f"crc32=0x{crc:08X}, hex_lines={hex_text.count(chr(10))}")
    return 0


def format_listing(assembler: Assembler) -> str:
    lines: List[str] = []
    for item in assembler.items:
        if item.kind in ("instr", "bytes", "words", "zero"):
            lines.append(f"{item.pc:04X}  {item.text}")
    return "\n".join(lines) + ("\n" if lines else "")


if __name__ == "__main__":
    sys.exit(main())
