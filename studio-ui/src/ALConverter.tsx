import { useState } from 'react';

type PreviewValue = number | string | boolean;
type PreviewInstruction = {
  op: string;
  arg?: PreviewValue | number | { name: string; argc: number };
};
type PreviewVariable = {
  name: string;
  type: 'int' | 'string' | 'boolean' | 'any';
  slot: number;
};
type PreviewProgram = { code: PreviewInstruction[]; vars: PreviewVariable[] };
type Diagnostic = { level: 'info' | 'warning' | 'error'; message: string };
type Conversion = {
  bytes?: Uint8Array;
  filename: string;
  sourceFormat: string;
  targetFormat: string;
  diagnostics: Diagnostic[];
};

const OPCODES = {
  PUSH_INT: 1, PUSH_STRING: 2, PUSH_BOOL: 3, LOAD: 4, STORE: 5,
  ADD: 6, SUB: 7, MUL: 8, DIV: 9, MOD: 10, NEG: 11, NOT: 12,
  EQ: 13, NE: 14, LT: 15, GT: 16, LE: 17, GE: 18, AND: 19, OR: 20,
  JUMP: 21, JUMP_FALSE: 22, PRINT: 23, POP: 24, HALT: 25,
  NEW_ARRAY: 26, ARRAY_GET: 27, ARRAY_SET: 28, ARRAY_LENGTH: 29,
  CALL: 30, RET: 31, NEW_OBJECT: 32, GET_FIELD: 33, SET_FIELD: 34,
  DUP: 35, NEW_ARRAY_SIZED: 36, UI_CALL: 37, PUSH_FLOAT: 38, PUSH_DOUBLE: 39
} as const;

const NATIVE_TO_PREVIEW: Record<number, string> = {
  1: 'PUSH', 2: 'PUSH', 3: 'PUSH', 4: 'LOAD', 5: 'STORE',
  6: 'ADD', 7: 'SUB', 8: 'MUL', 9: 'DIV', 10: 'MOD',
  11: 'NEG', 12: 'NOT', 13: 'EQ', 14: 'NE', 15: 'LT',
  16: 'GT', 17: 'LE', 18: 'GE', 19: 'AND', 20: 'OR',
  21: 'JMP', 22: 'JMP_FALSE', 23: 'PRINT', 25: 'HALT',
  38: 'PUSH', 39: 'PUSH'
};

class Reader {
  private offset = 0;
  private view: DataView;
  constructor(private readonly bytes: Uint8Array) {
    this.view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  }
  private take(length: number): number {
    if (!Number.isSafeInteger(length) || length < 0 || this.offset + length > this.bytes.length) {
      throw new Error('Truncated or invalid .room v10 data.');
    }
    const start = this.offset;
    this.offset += length;
    return start;
  }
  u8(): number { return this.view.getUint8(this.take(1)); }
  u32(): number { return this.view.getUint32(this.take(4), true); }
  i32(): number { return this.view.getInt32(this.take(4), true); }
  i64(): bigint { return this.view.getBigInt64(this.take(8), true); }
  string(): string {
    const length = this.u32();
    if (length > 1_000_000) throw new Error('String length exceeds the .room safety limit.');
    const start = this.take(length);
    return new TextDecoder('utf-8', { fatal: true }).decode(this.bytes.subarray(start, start + length));
  }
  done(): boolean { return this.offset === this.bytes.length; }
}

class Writer {
  private bytes: number[] = [];
  u8(value: number): void { this.bytes.push(value & 255); }
  u32(value: number): void {
    const v = value >>> 0;
    this.bytes.push(v & 255, (v >>> 8) & 255, (v >>> 16) & 255, (v >>> 24) & 255);
  }
  i32(value: number): void { this.u32(value >>> 0); }
  i64(value: bigint): void {
    let v = BigInt.asUintN(64, value);
    for (let i = 0; i < 8; i++) { this.bytes.push(Number(v & 255n)); v >>= 8n; }
  }
  string(value: string): void {
    const encoded = new TextEncoder().encode(value);
    if (encoded.length > 1_000_000) throw new Error('String exceeds the .room safety limit.');
    this.u32(encoded.length);
    for (const byte of encoded) this.bytes.push(byte);
  }
  finish(): Uint8Array { return new Uint8Array(this.bytes); }
}

function parseNativeRoom(bytes: Uint8Array) {
  if (bytes.length > 64 * 1024 * 1024) throw new Error('.room file exceeds 64 MiB.');
  const reader = new Reader(bytes);
  const magic = [reader.u8(), reader.u8(), reader.u8(), reader.u8()];
  if (magic.join(',') !== '65,76,82,77') throw new Error('Source is not a canonical ALRM .room file.');
  const version = reader.u32();
  if (version !== 10) throw new Error('Unsupported .room format version ' + version + '; this converter requires v10.');
  const classes: { name: string; base: number; fieldTypes: number[] }[] = [];
  const classCount = reader.u32();
  if (classCount > 10_000) throw new Error('Class count exceeds the .room safety limit.');
  for (let i = 0; i < classCount; i++) {
    const name = reader.string();
    const base = reader.i32();
    const fields = reader.u32();
    if (fields > 100_000) throw new Error('Class field count exceeds the safety limit.');
    const fieldTypes: number[] = [];
    for (let j = 0; j < fields; j++) fieldTypes.push(reader.u32());
    classes.push({ name, base, fieldTypes });
  }
  const count = reader.u32();
  if (count < 1 || count > 10_000) throw new Error('Invalid function count in .room v10.');
  const functions: {
    name: string; owner: number; returnType: number; params: number; locals: number;
    code: { op: number; arg: bigint; text: string }[];
  }[] = [];
  for (let f = 0; f < count; f++) {
    const name = reader.string();
    const owner = reader.i32();
    const returnType = reader.u32();
    const params = reader.u32();
    const locals = reader.u32();
    const instructionCount = reader.u32();
    if (locals > 100_000 || params > locals || instructionCount < 1 || instructionCount > 1_000_000) {
      throw new Error('Invalid function metadata or instruction count in .room v10.');
    }
    const code = [];
    for (let pc = 0; pc < instructionCount; pc++) {
      const op = reader.u8();
      const arg = reader.i64();
      const text = reader.string();
      if (op < 1 || op > 39) throw new Error('Unknown native opcode ' + op + ' at instruction ' + pc + '.');
      code.push({ op, arg, text });
    }
    functions.push({ name, owner, returnType, params, locals, code });
  }
  if (!reader.done()) throw new Error('.room v10 contains unexpected trailing bytes.');
  return { classes, functions };
}

type ParsedNativeRoom = ReturnType<typeof parseNativeRoom>;

function verifyNativeRoom(program: ParsedNativeRoom): void {
  const { classes, functions } = program;
  const validType = (value: number) => value <= 11 || (value >= 100 && value < 100 + classes.length);
  const classNames = new Set<string>();
  for (let index = 0; index < classes.length; index++) {
    const current = classes[index];
    if (!current.name || classNames.has(current.name)) {
      throw new Error('Bytecode verifier: duplicate or empty class name.');
    }
    classNames.add(current.name);
    if (current.base < -1 || current.base >= index) {
      throw new Error('Bytecode verifier: invalid class inheritance reference.');
    }
    if (current.fieldTypes.some(type => !validType(type))) {
      throw new Error('Bytecode verifier: invalid class field type.');
    }
  }

  if (!functions.length || functions[0].name !== 'main' || functions[0].owner !== -1) {
    throw new Error('Bytecode verifier: .room must start with a global main function.');
  }
  if (functions[0].returnType !== 6 || functions[0].params !== 0) {
    throw new Error('Bytecode verifier: invalid main function signature.');
  }

  const functionNames = new Set<string>();
  const returningUiCalls = new Set([
    'getInt', 'collides',
    'AL.Core.version', 'AL.Core.toString',
    'AL.Math.abs', 'AL.Math.min', 'AL.Math.max', 'AL.Math.clamp', 'AL.Math.sign',
    'AL.Math.sqrt', 'AL.Math.pow', 'AL.Math.floor', 'AL.Math.ceil', 'AL.Math.round',
    'AL.Math.sin', 'AL.Math.cos', 'AL.Math.tan', 'AL.Math.asin', 'AL.Math.acos',
    'AL.Math.atan', 'AL.Math.atan2', 'AL.Math.log', 'AL.Math.log10', 'AL.Math.exp',
    'AL.Math.radians', 'AL.Math.degrees', 'AL.Math.hypot', 'AL.Math.lerp',
    'AL.String.length', 'AL.String.trim', 'AL.String.upper', 'AL.String.lower',
    'AL.String.contains', 'AL.String.startsWith', 'AL.String.endsWith',
    'AL.String.replace', 'AL.String.isEmpty', 'AL.String.indexOf',
    'AL.String.lastIndexOf', 'AL.String.repeat',
    'AL.Collections.size', 'AL.Collections.copy', 'AL.Collections.contains',
    'AL.Collections.indexOf', 'AL.Collections.append', 'AL.Collections.removeAt',
    'AL.Collections.clear',
    'AL.Files.exists', 'AL.Files.readText', 'AL.Files.size', 'AL.Files.delete',
    'AL.Files.writeText', 'AL.Files.appendText',
    'AL.System.platform', 'AL.System.uptimeMillis', 'AL.System.randomInt',
    'AL.Network.resolve', 'AL.Network.canConnect',
    'AL.Database.put', 'AL.Database.get', 'AL.Database.contains', 'AL.Database.remove',
    'AL.Audio.isSupported'
  ]);

  for (let functionIndex = 0; functionIndex < functions.length; functionIndex++) {
    const fn = functions[functionIndex];
    if (!fn.name || functionNames.has(fn.name)) {
      throw new Error('Bytecode verifier: duplicate or empty function name.');
    }
    functionNames.add(fn.name);
    if (fn.owner < -1 || fn.owner >= classes.length) {
      throw new Error('Bytecode verifier: invalid method owner class.');
    }
    if (!validType(fn.returnType) || fn.params > fn.locals || fn.locals > 100_000) {
      throw new Error('Bytecode verifier: invalid function type or local metadata.');
    }
    if (fn.owner >= 0 && fn.locals < fn.params + 1) {
      throw new Error('Bytecode verifier: method has no local slot for its receiver.');
    }
    if (!fn.code.length) {
      throw new Error('Bytecode verifier: empty function body ' + fn.name + '.');
    }

    const depths = new Map<number, number>([[0, 0]]);
    const pending = [0];
    while (pending.length) {
      const pc = pending.pop()!;
      const instruction = fn.code[pc];
      const op = instruction.op;
      const arg = instruction.arg;
      let need = 0;
      let delta = 0;

      if ([OPCODES.LOAD, OPCODES.STORE].includes(op) &&
          (arg < 0n || arg >= BigInt(fn.locals))) {
        throw new Error('Bytecode verifier: invalid local slot at ' + fn.name + '[' + pc + '].');
      }
      if (op === OPCODES.PUSH_BOOL && arg !== 0n && arg !== 1n) {
        throw new Error('Bytecode verifier: invalid boolean constant at ' + fn.name + '[' + pc + '].');
      }
      if (op === OPCODES.NEW_OBJECT && (arg < 0n || arg >= BigInt(classes.length))) {
        throw new Error('Bytecode verifier: invalid object class at ' + fn.name + '[' + pc + '].');
      }
      if ((op === OPCODES.GET_FIELD || op === OPCODES.SET_FIELD) && (arg < 0n || arg > 100_000n)) {
        throw new Error('Bytecode verifier: invalid field index at ' + fn.name + '[' + pc + '].');
      }

      switch (op) {
        case OPCODES.PUSH_INT:
        case OPCODES.PUSH_STRING:
        case OPCODES.PUSH_BOOL:
        case OPCODES.PUSH_FLOAT:
        case OPCODES.PUSH_DOUBLE:
        case OPCODES.LOAD:
        case OPCODES.NEW_OBJECT:
          delta = 1;
          break;
        case OPCODES.STORE:
        case OPCODES.JUMP_FALSE:
        case OPCODES.PRINT:
        case OPCODES.POP:
        case OPCODES.ARRAY_LENGTH:
        case OPCODES.GET_FIELD:
        case OPCODES.DUP:
          need = 1;
          delta = op === OPCODES.DUP ? 1 : -1;
          break;
        case OPCODES.ADD:
        case OPCODES.SUB:
        case OPCODES.MUL:
        case OPCODES.DIV:
        case OPCODES.MOD:
        case OPCODES.EQ:
        case OPCODES.NE:
        case OPCODES.LT:
        case OPCODES.GT:
        case OPCODES.LE:
        case OPCODES.GE:
        case OPCODES.AND:
        case OPCODES.OR:
        case OPCODES.ARRAY_GET:
          need = 2;
          delta = -1;
          break;
        case OPCODES.ARRAY_SET:
        case OPCODES.SET_FIELD:
          need = op === OPCODES.ARRAY_SET ? 3 : 2;
          delta = op === OPCODES.ARRAY_SET ? -3 : -2;
          break;
        case OPCODES.NEW_ARRAY:
          if (arg < 0n || arg > 100_000n) {
            throw new Error('Bytecode verifier: invalid array literal size at ' + fn.name + '[' + pc + '].');
          }
          need = Number(arg);
          delta = 1 - need;
          break;
        case OPCODES.NEW_ARRAY_SIZED:
          if (![0n, 1n, 2n, 8n, 9n].includes(arg)) {
            throw new Error('Bytecode verifier: invalid sized-array element type at ' + fn.name + '[' + pc + '].');
          }
          need = 1;
          break;
        case OPCODES.UI_CALL:
          if (arg < 0n || arg > 6n) {
            throw new Error('Bytecode verifier: invalid host-call argument count at ' + fn.name + '[' + pc + '].');
          }
          need = Number(arg);
          delta = (returningUiCalls.has(instruction.text) ? 1 : 0) - need;
          break;
        case OPCODES.CALL: {
          if (arg <= 0n || arg >= BigInt(functions.length)) {
            throw new Error('Bytecode verifier: invalid call target at ' + fn.name + '[' + pc + '].');
          }
          const target = functions[Number(arg)];
          need = target.params + (target.owner >= 0 ? 1 : 0);
          delta = (target.returnType === 6 ? 0 : 1) - need;
          break;
        }
        case OPCODES.RET:
          need = fn.returnType === 6 ? 0 : 1;
          break;
        case OPCODES.JUMP:
        case OPCODES.HALT:
          break;
        default:
          throw new Error('Bytecode verifier: unsupported opcode ' + op + ' at ' + fn.name + '[' + pc + '].');
      }

      const before = depths.get(pc)!;
      if (before < need) {
        throw new Error('Bytecode verifier: operand-stack underflow at ' + fn.name + '[' + pc + '].');
      }
      if (op === OPCODES.RET) {
        if (before !== need) throw new Error('Bytecode verifier: invalid operand stack at RET in ' + fn.name + '.');
        continue;
      }
      if (op === OPCODES.HALT) {
        if (functionIndex !== 0 || fn.name !== 'main' || before !== 0) {
          throw new Error('Bytecode verifier: invalid HALT at ' + fn.name + '[' + pc + '].');
        }
        continue;
      }

      const after = before + delta;
      if (after < 0 || after > 1_000_000) {
        throw new Error('Bytecode verifier: operand stack exceeds its safety limit in ' + fn.name + '.');
      }
      const visit = (destination: bigint) => {
        if (destination < 0n || destination >= BigInt(fn.code.length)) {
          throw new Error('Bytecode verifier: invalid jump target at ' + fn.name + '[' + pc + '].');
        }
        const target = Number(destination);
        const known = depths.get(target);
        if (known === undefined) {
          depths.set(target, after);
          pending.push(target);
        } else if (known !== after) {
          throw new Error('Bytecode verifier: inconsistent stack depth at control-flow join in ' + fn.name + '.');
        }
      };

      if (op === OPCODES.JUMP) {
        visit(arg);
      } else if (op === OPCODES.JUMP_FALSE) {
        visit(arg);
        if (pc + 1 < fn.code.length) visit(BigInt(pc + 1));
        else throw new Error('Bytecode verifier: conditional branch falls off function ' + fn.name + '.');
      } else {
        if (pc + 1 >= fn.code.length) {
          throw new Error('Bytecode verifier: execution can fall off function ' + fn.name + '.');
        }
        visit(BigInt(pc + 1));
      }
    }
  }
}

function fromNative(bytes: Uint8Array): Conversion {
  const parsed = parseNativeRoom(bytes);
  verifyNativeRoom(parsed);
  const diagnostics: Diagnostic[] = [];
  const fn = parsed.functions[0];
  if (parsed.classes.length) diagnostics.push({ level: 'error', message: 'Native classes, fields or inheritance cannot be represented in the current Browser Edition.' });
  if (parsed.functions.length !== 1) diagnostics.push({ level: 'error', message: 'Browser Edition currently requires exactly one global main() function; helper functions and recursion are unsupported.' });
  if (!fn || fn.name !== 'main' || fn.owner !== -1 || fn.returnType !== 6 || fn.params !== 0) {
    diagnostics.push({ level: 'error', message: 'The native entry function must be a global void main() with no parameters.' });
  }
  if (fn) {
    if (fn.code[fn.code.length - 1]?.op !== OPCODES.HALT) {
      diagnostics.push({ level: 'error', message: 'Native main() must end with HALT before it can be represented by the Browser preview VM.' });
    }
    const code: PreviewInstruction[] = [];
    for (let pc = 0; pc < fn.code.length; pc++) {
      const ins = fn.code[pc];
      const op = NATIVE_TO_PREVIEW[ins.op];
      if (!op) {
        diagnostics.push({ level: 'error', message: 'Unsupported native instruction ' + ins.op + ' at main[' + pc + ']' + (ins.op === OPCODES.UI_CALL ? ' (' + ins.text + ')' : '') + '.' });
        continue;
      }
      if ((ins.op === OPCODES.LOAD || ins.op === OPCODES.STORE) &&
          (ins.arg < 0n || ins.arg >= BigInt(fn.locals))) {
        diagnostics.push({ level: 'error', message: 'Invalid local slot at main[' + pc + '].' });
        continue;
      }
      if (ins.op === OPCODES.JUMP || ins.op === OPCODES.JUMP_FALSE) {
        if (ins.arg < 0n || ins.arg >= BigInt(fn.code.length)) {
          diagnostics.push({ level: 'error', message: 'Invalid jump target at main[' + pc + '].' });
          continue;
        }
      }
      if (ins.op === OPCODES.PUSH_INT) {
        const value = Number(ins.arg);
        if (!Number.isSafeInteger(value)) {
          diagnostics.push({ level: 'error', message: '64-bit integer at main[' + pc + '] is outside JavaScript safe-integer range; conversion would be lossy.' });
          continue;
        }
        code.push({ op, arg: value });
      } else if (ins.op === OPCODES.PUSH_STRING) {
        code.push({ op, arg: ins.text });
      } else if (ins.op === OPCODES.PUSH_BOOL) {
        if (ins.arg !== 0n && ins.arg !== 1n) {
          diagnostics.push({ level: 'error', message: 'Invalid boolean constant at main[' + pc + '].' });
          continue;
        }
        code.push({ op, arg: ins.arg === 1n });
      } else if (ins.op === OPCODES.PUSH_FLOAT) {
        const raw = new ArrayBuffer(4);
        new DataView(raw).setUint32(0, Number(BigInt.asUintN(32, ins.arg)), true);
        const value = new DataView(raw).getFloat32(0, true);
        if (!Number.isFinite(value)) {
          diagnostics.push({ level: 'error', message: 'Non-finite float at main[' + pc + '] cannot be represented safely in the Browser preview.' });
          continue;
        }
        code.push({ op, arg: value });
      } else if (ins.op === OPCODES.PUSH_DOUBLE) {
        const raw = new ArrayBuffer(8);
        new DataView(raw).setBigInt64(0, ins.arg, true);
        const value = new DataView(raw).getFloat64(0, true);
        if (!Number.isFinite(value)) {
          diagnostics.push({ level: 'error', message: 'Non-finite double at main[' + pc + '] cannot be represented safely in the Browser preview.' });
          continue;
        }
        code.push({ op, arg: value });
      } else {
        const numeric = Number(ins.arg);
        if (!Number.isSafeInteger(numeric)) {
          diagnostics.push({ level: 'error', message: 'Instruction argument is outside JavaScript safe-integer range at main[' + pc + '].' });
          continue;
        }
        code.push({ op, ...(ins.op === OPCODES.LOAD || ins.op === OPCODES.STORE || ins.op === OPCODES.JUMP || ins.op === OPCODES.JUMP_FALSE ? { arg: numeric } : {}) });
      }
    }
    if (!diagnostics.some(item => item.level === 'error')) {
      const vars: PreviewVariable[] = Array.from({ length: fn.locals }, (_, slot) => ({
        name: 'slot_' + slot, type: 'any', slot
      }));
      diagnostics.push({ level: 'warning', message: 'Native bytecode does not store AL variable names or source types. Browser variables were reconstructed as slot_N with dynamic type; source-level names and declared types cannot be recovered.' });
      diagnostics.push({ level: 'info', message: 'Only the scalar portable instruction subset was converted. The original native file was read without modification.' });
      const program: PreviewProgram = { code, vars };
      const body = new TextEncoder().encode(JSON.stringify({ format: 'ALVM_ROOM', version: 1, ...program }));
      const output = new Uint8Array(5 + body.length);
      output.set([65, 76, 86, 77, 1], 0);
      output.set(body, 5);
      return { bytes: output, filename: 'Converted-Browser.room', sourceFormat: 'ALRM .room v10', targetFormat: 'ALVM Browser ROOM v1', diagnostics };
    }
  }
  return { filename: 'Converted-Browser.room', sourceFormat: 'ALRM .room v10', targetFormat: 'ALVM Browser ROOM v1', diagnostics };
}

function parseBrowserRoom(bytes: Uint8Array): PreviewProgram {
  if (bytes.length > 64 * 1024 * 1024 || bytes.length < 6) throw new Error('Invalid Browser .room file size.');
  if (bytes[0] !== 65 || bytes[1] !== 76 || bytes[2] !== 86 || bytes[3] !== 77 || bytes[4] !== 1) {
    throw new Error('Source is not a Browser Edition ALVM ROOM v1 file.');
  }
  const parsed = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(bytes.subarray(5))) as {
    format?: string; version?: number; code?: PreviewInstruction[]; vars?: PreviewVariable[];
  };
  if (parsed.format !== 'ALVM_ROOM' || parsed.version !== 1 || !Array.isArray(parsed.code) || !Array.isArray(parsed.vars)) {
    throw new Error('Invalid Browser ROOM v1 structure.');
  }
  if (parsed.code.length < 1 || parsed.code.length > 1_000_000 || parsed.vars.length > 100_000) {
    throw new Error('Browser program exceeds the conversion safety limits.');
  }
  return { code: parsed.code, vars: parsed.vars };
}

function toNative(bytes: Uint8Array): Conversion {
  const program = parseBrowserRoom(bytes);
  const diagnostics: Diagnostic[] = [];
  const slots = new Set<number>();
  for (const variable of program.vars) {
    if (!variable || !Number.isSafeInteger(variable.slot) || variable.slot < 0 || variable.slot >= 100_000 ||
        !['int', 'string', 'boolean', 'any'].includes(variable.type)) {
      diagnostics.push({ level: 'error', message: 'Invalid Browser variable metadata.' });
    } else if (slots.has(variable.slot)) {
      diagnostics.push({ level: 'error', message: 'Duplicate Browser variable slot ' + variable.slot + '.' });
    } else slots.add(variable.slot);
  }
  let highestSlot = -1;
  for (const slot of slots) if (slot > highestSlot) highestSlot = slot;
  const localCount = highestSlot + 1;
  if (slots.size !== localCount) {
    diagnostics.push({ level: 'error', message: 'Browser local slots must be contiguous from zero; sparse slot tables cannot be represented without changing variable indexes.' });
  }
  const mapping: Record<string, number> = {
    ADD: OPCODES.ADD, SUB: OPCODES.SUB, MUL: OPCODES.MUL, DIV: OPCODES.DIV, MOD: OPCODES.MOD,
    NEG: OPCODES.NEG, NOT: OPCODES.NOT, EQ: OPCODES.EQ, NE: OPCODES.NE, LT: OPCODES.LT,
    GT: OPCODES.GT, LE: OPCODES.LE, GE: OPCODES.GE, AND: OPCODES.AND, OR: OPCODES.OR,
    JMP: OPCODES.JUMP, JMP_FALSE: OPCODES.JUMP_FALSE, PRINT: OPCODES.PRINT, HALT: OPCODES.HALT,
    LOAD: OPCODES.LOAD, STORE: OPCODES.STORE
  };
  const nativeCode: { op: number; arg: bigint; text: string }[] = [];
  for (let pc = 0; pc < program.code.length; pc++) {
    const ins = program.code[pc];
    if (!ins || typeof ins.op !== 'string') {
      diagnostics.push({ level: 'error', message: 'Malformed Browser instruction at index ' + pc + '.' });
      continue;
    }
    let op: number | undefined;
    let arg = 0n;
    let text = '';
    if (ins.op === 'PUSH') {
      if (typeof ins.arg === 'string') { op = OPCODES.PUSH_STRING; text = ins.arg; }
      else if (typeof ins.arg === 'boolean') { op = OPCODES.PUSH_BOOL; arg = ins.arg ? 1n : 0n; }
      else if (typeof ins.arg === 'number' && Number.isFinite(ins.arg)) {
        if (Number.isInteger(ins.arg)) {
          if (!Number.isSafeInteger(ins.arg)) {
            diagnostics.push({ level: 'error', message: 'Browser numeric literal at index ' + pc + ' exceeds JavaScript safe integer precision.' });
            continue;
          }
          op = OPCODES.PUSH_INT; arg = BigInt(ins.arg);
        } else {
          op = OPCODES.PUSH_DOUBLE;
          const raw = new ArrayBuffer(8);
          new DataView(raw).setFloat64(0, ins.arg, true);
          arg = new DataView(raw).getBigInt64(0, true);
        }
      } else {
        diagnostics.push({ level: 'error', message: 'Unsupported PUSH value at Browser instruction ' + pc + '.' });
        continue;
      }
    } else if (ins.op === 'GAME_CALL') {
      diagnostics.push({ level: 'error', message: 'Browser preview GAME_CALL at instruction ' + pc + ' has no native AL API mapping; it was not discarded.' });
      continue;
    } else {
      op = mapping[ins.op];
      if (op === undefined) {
        diagnostics.push({ level: 'error', message: 'Unsupported Browser instruction ' + ins.op + ' at index ' + pc + '; it was not discarded.' });
        continue;
      }
      if (ins.op === 'LOAD' || ins.op === 'STORE' || ins.op === 'JMP' || ins.op === 'JMP_FALSE') {
        const value = Number(ins.arg);
        if (!Number.isSafeInteger(value)) {
          diagnostics.push({ level: 'error', message: 'Invalid numeric argument for ' + ins.op + ' at index ' + pc + '.' });
          continue;
        }
        arg = BigInt(value);
        if ((ins.op === 'LOAD' || ins.op === 'STORE') && (value < 0 || value >= localCount)) {
          diagnostics.push({ level: 'error', message: 'Invalid variable slot for ' + ins.op + ' at index ' + pc + '.' });
          continue;
        }
        if ((ins.op === 'JMP' || ins.op === 'JMP_FALSE') && (value < 0 || value >= program.code.length)) {
          diagnostics.push({ level: 'error', message: 'Invalid jump destination for ' + ins.op + ' at index ' + pc + '.' });
          continue;
        }
      }
    }
    nativeCode.push({ op, arg, text });
  }
  if (nativeCode[nativeCode.length - 1]?.op !== OPCODES.HALT) {
    diagnostics.push({ level: 'error', message: 'Browser main program must end with HALT so every fall-through path has a valid native terminal instruction.' });
  }
  if (!diagnostics.some(item => item.level === 'error')) {
    const writer = new Writer();
    writer.u8(65); writer.u8(76); writer.u8(82); writer.u8(77);
    writer.u32(10);
    writer.u32(0);
    writer.u32(1);
    writer.string('main');
    writer.i32(-1);
    writer.u32(6); // Type::Void
    writer.u32(0);
    writer.u32(localCount);
    writer.u32(nativeCode.length);
    for (const instruction of nativeCode) {
      writer.u8(instruction.op);
      writer.i64(instruction.arg);
      writer.string(instruction.text);
    }
    const nativeBytes = writer.finish();
    verifyNativeRoom(parseNativeRoom(nativeBytes));
    diagnostics.push({ level: 'warning', message: 'Browser source variable names and declared types are not serialized in native .room v10; only local slot indexes and executable values are retained.' });
    diagnostics.push({ level: 'info', message: 'Browser scalar instructions were encoded as canonical ALRM .room v10. The original Browser .room file was not modified.' });
    return { bytes: nativeBytes, filename: 'Converted-Native.room', sourceFormat: 'ALVM Browser ROOM v1', targetFormat: 'ALRM .room v10', diagnostics };
  }
  return { filename: 'Converted-Native.room', sourceFormat: 'ALVM Browser ROOM v1', targetFormat: 'ALRM .room v10', diagnostics };
}

export default function ALConverter() {
  const [direction, setDirection] = useState<'native-to-browser' | 'browser-to-native'>('native-to-browser');
  const [file, setFile] = useState<File | null>(null);
  const [report, setReport] = useState<Conversion | null>(null);
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const convert = async () => {
    if (!file) { setError('Select a .room file first.'); return; }
    setBusy(true);
    setError('');
    setReport(null);
    try {
      const bytes = new Uint8Array(await file.arrayBuffer());
      const result = direction === 'native-to-browser' ? fromNative(bytes) : toNative(bytes);
      setReport(result);
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : String(cause));
    } finally {
      setBusy(false);
    }
  };

  const download = () => {
    if (!report?.bytes) return;
    try {
      if (window.Android?.saveConvertedFile) {
        if (report.bytes.byteLength > 32 * 1024 * 1024) {
          setError('Android Save picker supports converted files up to 32 MiB.');
          return;
        }
        let binary = '';
        for (let offset = 0; offset < report.bytes.length; offset += 0x8000) {
          const end = Math.min(offset + 0x8000, report.bytes.length);
          binary += String.fromCharCode(...report.bytes.subarray(offset, end));
        }
        window.Android.saveConvertedFile(report.filename, btoa(binary));
        return;
      }
      const buffer = report.bytes.buffer.slice(
        report.bytes.byteOffset,
        report.bytes.byteOffset + report.bytes.byteLength
      ) as ArrayBuffer;
      const url = URL.createObjectURL(new Blob([buffer], { type: 'application/octet-stream' }));
      const anchor = document.createElement('a');
      anchor.href = url;
      anchor.download = report.filename;
      anchor.click();
      URL.revokeObjectURL(url);
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : String(cause));
    }
  };

  return (
    <section className="al-converter">
      <div className="al-converter-heading">
        <div>
          <h2>AL Converter</h2>
          <p>Translate the supported portable bytecode subset between Native and Browser editions.</p>
        </div>
        <span className="al-converter-version">.room v10 ↔ Browser v1</span>
      </div>
      <div className="al-converter-direction">
        <button className={direction === 'native-to-browser' ? 'selected' : ''} onClick={() => { setDirection('native-to-browser'); setReport(null); setError(''); setFile(null); }}>
          Native → Browser
        </button>
        <button className={direction === 'browser-to-native' ? 'selected' : ''} onClick={() => { setDirection('browser-to-native'); setReport(null); setError(''); setFile(null); }}>
          Browser → Native
        </button>
      </div>
      <div className="al-converter-file">
        <label htmlFor="al-converter-input">Source bytecode file</label>
        <input id="al-converter-input" type="file" accept=".room,.bin" onChange={event => { setFile(event.target.files?.[0] || null); setReport(null); setError(''); }} />
        <p>{direction === 'native-to-browser'
          ? 'Choose a canonical ALRM .room v10 file from Native Edition.'
          : 'Choose a Browser Edition ALVM ROOM v1 file.'}</p>
      </div>
      <div className="al-converter-actions">
        <button className="convert-run" onClick={() => void convert()} disabled={!file || busy}>{busy ? 'Checking…' : 'Analyze and Convert'}</button>
        <span>Original input is read-only. Unsupported operations block export.</span>
      </div>
      {error && <div className="al-converter-error">{error}</div>}
      {report && (
        <div className="al-converter-report">
          <div className="al-converter-report-head">
            <strong>{report.bytes ? 'Conversion ready' : 'Conversion blocked'}</strong>
            <span>{report.sourceFormat} → {report.targetFormat}</span>
          </div>
          {report.diagnostics.map((item, index) => (
            <div className={'al-converter-diagnostic ' + item.level} key={index}>
              <b>{item.level.toUpperCase()}</b><span>{item.message}</span>
            </div>
          ))}
          {report.bytes && <button className="convert-download" onClick={download}>Download {report.filename}</button>}
        </div>
      )}
      <div className="al-converter-limit">
        <b>Conversion boundary</b>
        <p>Scalar values, arithmetic, comparisons, branches and print are supported. Arrays, class/object instructions, helper functions, recursion and host-specific UI/network/storage calls are reported as unsupported; they are never silently removed.</p>
      </div>
    </section>
  );
}
