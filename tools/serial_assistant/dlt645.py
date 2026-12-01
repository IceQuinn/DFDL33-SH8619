"""DL/T 645-2007 frame, stream and configurable data-area codecs."""

from __future__ import annotations

import json
import re
import struct
from dataclasses import dataclass, field
from datetime import datetime
from decimal import Decimal, InvalidOperation
from pathlib import Path
from typing import Any, Iterable, Mapping, Optional


CONTROL_NAMES = {
    0x08: "广播校时",
    0x11: "读数据",
    0x12: "读后续数据",
    0x13: "读通信地址",
    0x14: "写数据",
    0x15: "写通信地址",
    0x16: "冻结命令",
    0x17: "更改通信速率",
    0x18: "修改密码",
    0x19: "最大需量清零",
    0x1A: "电表清零",
    0x1B: "事件清零",
}

ERROR_BITS = {
    0: "其他错误",
    1: "无请求数据",
    2: "密码错误/未授权",
    3: "通信速率不能更改",
    4: "年时区数超",
    5: "日时段数超",
    6: "费率数超",
}

DESCRIPTOR_DATA_TYPES = {
    0: "int_8", 1: "uint_8", 2: "int_16", 3: "uint_16", 4: "int_32", 5: "uint_32",
    6: "float_32", 7: "float_64", 8: "ASCII", 9: "BCD", 10: "BCD_TIME", 11: "BIT_FIELD",
}
DESCRIPTOR_BYTE_ORDERS = {0: "ABCD", 1: "CDAB", 2: "BADC", 3: "DCBA"}


def hex_bytes(data: bytes) -> str:
    return " ".join(f"{value:02X}" for value in data)


def checksum(data: bytes) -> int:
    return sum(data) & 0xFF


def add_33(data: bytes) -> bytes:
    return bytes((value + 0x33) & 0xFF for value in data)


def subtract_33(data: bytes) -> bytes:
    return bytes((value - 0x33) & 0xFF for value in data)


def normalize_address(address: str) -> str:
    value = re.sub(r"[\s-]", "", address).upper()
    if value == "A" * 12:
        return value
    if not re.fullmatch(r"\d{12}", value):
        raise ValueError("645通信地址必须是12位十进制数字，广播地址可填写12个A")
    return value


def uses_control_readback_cache(data_identifier: str) -> bool:
    """开关机、五类即时控制（单台及全控）和两类时段全控使用FF可回写缓存。"""
    di = normalize_di(data_identifier)
    return (di in ("04E60BFF", "04E60CFF") or
            (di[:6] in ("04E604", "04E605", "04E606", "04E607", "04E608", "04E609") and
             (1 <= int(di[6:], 16) <= 12 or di[6:] == "FF")))


def encode_address(address: str) -> bytes:
    value = normalize_address(address)
    return bytes.fromhex(value)[::-1]


def decode_address(raw: bytes) -> str:
    if len(raw) != 6:
        raise ValueError("645通信地址必须是6字节")
    return raw[::-1].hex().upper()


def normalize_di(data_identifier: str) -> str:
    value = re.sub(r"[\s-]", "", data_identifier).upper()
    if not re.fullmatch(r"[0-9A-F]{8}", value):
        raise ValueError("数据标识必须是8位十六进制字符")
    return value


def encode_di(data_identifier: str) -> bytes:
    return bytes.fromhex(normalize_di(data_identifier))[::-1]


def decode_di(raw: bytes) -> str:
    if len(raw) != 4:
        raise ValueError("DL/T 645-2007数据标识必须是4字节")
    return raw[::-1].hex().upper()


def build_frame(address: str, control: int, clear_data: bytes = b"", preamble: int = 0) -> bytes:
    if not 0 <= control <= 0xFF:
        raise ValueError("控制码必须为一个字节")
    if not 0 <= preamble <= 16:
        raise ValueError("前导FE数量必须为0~16")
    if len(clear_data) > 255:
        raise ValueError("数据域不能超过255字节")
    body = bytes((0x68,)) + encode_address(address) + bytes((0x68, control, len(clear_data))) + add_33(clear_data)
    return b"\xFE" * preamble + body + bytes((checksum(body), 0x16))


def build_read_address(preamble: int = 4) -> bytes:
    return build_frame("AAAAAAAAAAAA", 0x13, preamble=preamble)


def build_broadcast_time_sync(local_time: datetime | None = None, preamble: int = 4) -> bytes:
    """按电脑本地时间生成0x08广播校时报文，数据域只有秒、分、时、日、月、年六字节BCD。"""
    clock = datetime.now() if local_time is None else local_time  # 未显式指定时间时取电脑本地时间，不使用UTC时间。
    if not 2000 <= clock.year <= 2099:  # 单片机把两位BCD年份解释为2000～2099，拒绝无法准确表示的年份。
        raise ValueError("645广播校时仅支持2000～2099年")
    clear_data = bytes.fromhex(clock.strftime("%S%M%H%d%m%y"))  # 业务数据按秒、分、时、日、月、年线序编码，不包含星期或数据标识。
    return build_frame("AAAAAAAAAAAA", 0x08, clear_data, preamble)  # 固定使用广播地址，由通用组帧统一处理前导FE、加0x33及CS。


def build_write_address(new_address: str, preamble: int = 4) -> bytes:
    """生成0x15写通信地址请求，地址域使用广播地址，数据域携带低字节在前的新地址。"""
    normalized = normalize_address(new_address)  # 写入地址沿用统一的12位格式检查，避免界面与协议编码规则不一致。
    if normalized in ("AAAAAAAAAAAA", "999999999999"):  # 广播地址和通配地址只能用于寻址，不能保存为设备地址。
        raise ValueError("新645通信地址不能使用广播地址或通配地址")
    return build_frame("AAAAAAAAAAAA", 0x15, encode_address(normalized), preamble)


def build_read_data(
    address: str,
    data_identifier: str,
    preamble: int = 0,
    follow_up: bool = False,
    sequence: int = 0,
    request_payload: bytes = b"",
) -> bytes:
    clear_data = encode_di(data_identifier)
    if follow_up:
        if request_payload:
            raise ValueError("读后续数据请求不能携带普通读取参数")
        if not 0 <= sequence <= 0xFF:
            raise ValueError("后续帧序号必须为0~255")
        clear_data += bytes((sequence,))
    else:
        clear_data += request_payload
    return build_frame(address, 0x12 if follow_up else 0x11, clear_data, preamble)


def _fixed_hex(value: str, byte_length: int, label: str) -> bytes:
    cleaned = re.sub(r"[\s-]", "", value).upper()
    if not re.fullmatch(rf"[0-9A-F]{{{byte_length * 2}}}", cleaned):
        raise ValueError(f"{label}必须是{byte_length * 2}位十六进制字符")
    return bytes.fromhex(cleaned)


def build_write_data(
    address: str,
    data_identifier: str,
    payload: bytes,
    password_permission: str = "00",
    password: str = "000000",
    operator_code: str = "00000000",
    preamble: int = 0,
    include_security: bool = True,
) -> bytes:
    clear_data = encode_di(data_identifier)
    if include_security:
        clear_data += _fixed_hex(password_permission, 1, "密码权限")
        clear_data += _fixed_hex(password, 3, "密码")
        clear_data += _fixed_hex(operator_code, 4, "操作者代码")
    clear_data += payload
    return build_frame(address, 0x14, clear_data, preamble)


@dataclass(frozen=True)
class DLT645Result:
    valid: bool
    raw: bytes
    preamble_count: int
    address: Optional[str]
    control: Optional[int]
    operation: str
    direction: str
    abnormal: bool
    follow_up: bool
    checksum_ok: bool
    received_checksum: Optional[int]
    calculated_checksum: Optional[int]
    clear_data: bytes = b""
    data_identifier: Optional[str] = None
    payload: bytes = b""
    error_code: Optional[int] = None
    error_text: str = ""
    detail: str = ""
    decoded_values: tuple[tuple[str, str, str], ...] = ()
    frame_sequence: Optional[int] = None


def parse_frame(frame: bytes, registry: Optional["DataIdentifierRegistry"] = None) -> DLT645Result:
    raw = bytes(frame)
    preamble = 0
    while preamble < len(raw) and raw[preamble] == 0xFE:
        preamble += 1
    body = raw[preamble:]
    if len(body) < 12:
        return DLT645Result(False, raw, preamble, None, None, "未知", "未知", False, False,
                            False, None, None, detail="报文过短")
    address = decode_address(body[1:7]) if body[0] == 0x68 else None
    control = body[8] if len(body) > 8 else None
    direction = "从机→主机" if control is not None and control & 0x80 else "主机→从机"
    abnormal = bool(control is not None and control & 0x40)
    follow_up = bool(control is not None and control & 0x20)
    function = control & 0x1F if control is not None else -1
    operation = CONTROL_NAMES.get(function, f"未知功能 0x{function:02X}")
    details: list[str] = []
    structure_ok = True
    if address and not re.fullmatch(r"(?:\d{12}|A{12})", address):
        details.append(f"通信地址不是有效BCD：{address}")
        structure_ok = False
    if body[0] != 0x68:
        details.append("缺少起始符68")
        structure_ok = False
    if body[7] != 0x68:
        details.append("第二个起始符不是68")
        structure_ok = False
    length = body[9]
    expected = 12 + length
    if len(body) != expected:
        details.append(f"报文长度{len(body)}字节，应为{expected}字节")
        structure_ok = False
    data_end = min(10 + length, max(10, len(body) - 2))
    wire_data = body[10:data_end]
    clear_data = subtract_33(wire_data)
    received = body[10 + length] if len(body) > 10 + length else None
    calculated = checksum(body[:10 + length]) if len(body) >= 10 + length else None
    checksum_ok = received is not None and calculated == received
    if not checksum_ok:
        details.append("校验和错误")
    if len(body) <= 11 + length or body[11 + length] != 0x16:
        details.append("缺少结束符16")
        structure_ok = False

    data_identifier = None
    payload = b""
    error_code = None
    error_text = ""
    decoded: tuple[tuple[str, str, str], ...] = ()
    frame_sequence = None
    if abnormal:
        if clear_data:
            error_code = clear_data[0]
            messages = [text for bit, text in ERROR_BITS.items() if error_code & (1 << bit)]
            error_text = "、".join(messages) or f"未知错误 0x{error_code:02X}"
            details.append(error_text)
        else:
            details.append("异常响应缺少错误码")
            structure_ok = False
    elif function == 0x08 and direction == "主机→从机":  # 广播校时没有DI和安全字段，必须独立解析六字节时间。
        payload = clear_data  # 保留减0x33后的时间字节，便于人工核对秒、分、时、日、月、年线序。
        if len(clear_data) == 6:  # 完整六字节时间才允许继续读取各日期字段，避免解析越界。
            try:
                if any((value >> 4) > 9 or (value & 0x0F) > 9 for value in clear_data):  # 每个半字节必须是十进制BCD数字。
                    raise ValueError("广播校时时间包含无效BCD")
                time_values = tuple((value >> 4) * 10 + (value & 0x0F) for value in clear_data)  # BCD依次转换为秒、分、时、日、月、两位年。
                clock = datetime(2000 + time_values[5], time_values[4], time_values[3],
                                 time_values[2], time_values[1], time_values[0])  # 日期对象统一校验闰年、每月天数及时间范围。
                decoded = (("校时时间", clock.strftime("%Y-%m-%d %H:%M:%S"), ""),)  # 主界面和结构化详情同时显示实际校时时间。
                details.append("广播校时命令不返回应答")
            except ValueError as exc:
                details.append(f"广播校时时间无效：{exc}")
                structure_ok = False
        else:
            details.append(f"广播校时数据域长度为{len(clear_data)}字节，应为6字节")
            structure_ok = False
    elif function in (0x11, 0x12, 0x14) and len(clear_data) >= 4:
        data_identifier = decode_di(clear_data[:4])
        if function == 0x14 and direction == "主机→从机":
            # Standard write requests carry 4 password bytes and 4 operator bytes.
            include_security = bool(registry.defaults.get("write_include_security", True)) if registry else True
            if include_security and len(clear_data) < 12:
                details.append("标准写数据请求缺少密码或操作者代码")
                structure_ok = False
                payload = b""
            else:
                payload = clear_data[12:] if include_security else clear_data[4:]
        else:
            payload = clear_data[4:]
            if function == 0x12 or follow_up:
                if payload:
                    frame_sequence = payload[-1]
                    payload = payload[:-1]
                else:
                    details.append("后续数据帧缺少帧序号")
                    structure_ok = False
        definition = registry.get(data_identifier) if registry and data_identifier else None
        strict_response = bool(definition and definition.read_response.get("strict_length")
                               and direction == "从机→主机" and function == 0x11)
        if registry and data_identifier and (payload or strict_response) and not follow_up and function != 0x12:
            try:
                if function == 0x14 and direction == "主机→从机":
                    section = "write_request"
                elif function == 0x11 and direction == "主机→从机":
                    section = "read_request"
                else:
                    section = "read_response"
                decoded = tuple(registry.decode(data_identifier, payload, section))
            except ValueError as exc:
                details.append(str(exc))
                structure_ok = False
        if (data_identifier == "06000001" and direction == "从机→主机"
                and function == 0x11 and not payload and not follow_up):
            details.append("给定时间负荷记录正常空应答（无匹配记录）")
    elif function in (0x11, 0x12) and clear_data:
        details.append("数据域不足4字节，无法取得数据标识")
        structure_ok = False
    elif function == 0x15 and direction == "主机→从机":
        if len(clear_data) == 6:  # 写地址请求必须携带完整的6字节BCD地址，按低字节在前进行解析。
            try:
                written_address = decode_address(clear_data)
                if not re.fullmatch(r"\d{12}", written_address) or written_address == "999999999999":  # 保存地址必须是非通配的12位十进制BCD。
                    raise ValueError("写入通信地址不是可保存的12位BCD地址")
                payload = clear_data  # 保留写入地址原始数据，便于HEX解析窗口核对报文内容。
                details.append(f"新通信地址={written_address}")
            except ValueError as exc:
                details.append(str(exc))
                structure_ok = False
        else:
            details.append(f"写通信地址数据域长度为{len(clear_data)}字节，应为6字节")
            structure_ok = False

    return DLT645Result(
        structure_ok and checksum_ok, raw, preamble, address, control, operation, direction,
        abnormal, follow_up, checksum_ok, received, calculated, clear_data, data_identifier,
        payload, error_code, error_text, "；".join(details), decoded, frame_sequence,
    )


def looks_like_frame(data: bytes) -> bool:
    offset = 0
    while offset < len(data) and data[offset] == 0xFE:
        offset += 1
    return len(data) >= offset + 8 and data[offset] == 0x68 and data[offset + 7] == 0x68


class DLT645StreamParser:
    """Extract complete 645 frames from fragmented, concatenated or noisy bytes."""

    def __init__(self) -> None:
        self.buffer = bytearray()
        self.unparsed = bytearray()

    def _discard(self, count: int) -> None:
        """Move bytes that cannot belong to a valid frame into the visible reject buffer."""
        if count > 0:
            self.unparsed.extend(self.buffer[:count])
            del self.buffer[:count]

    def take_unparsed(self, finalize: bool = False) -> bytes:
        """Return rejected bytes; optionally treat an idle-ended partial frame as rejected."""
        if finalize and self.buffer:
            self.unparsed.extend(self.buffer)
            self.buffer.clear()
        data = bytes(self.unparsed)
        self.unparsed.clear()
        return data

    def feed(self, data: bytes) -> list[bytes]:
        self.buffer.extend(data)
        frames: list[bytes] = []
        while self.buffer:
            start = self.buffer.find(0x68)
            if start < 0:
                # Retain only a trailing run of possible preamble bytes.
                suffix = 0
                for value in reversed(self.buffer):
                    if value != 0xFE or suffix >= 16:
                        break
                    suffix += 1
                self._discard(len(self.buffer) - suffix)
                break
            preamble_start = start
            while preamble_start > 0 and self.buffer[preamble_start - 1] == 0xFE:
                preamble_start -= 1
            if start + 10 > len(self.buffer):
                if preamble_start:
                    self._discard(preamble_start)
                break
            if self.buffer[start + 7] != 0x68:
                self._discard(start + 1)
                continue
            total_body = 12 + self.buffer[start + 9]
            end = start + total_body
            if end > len(self.buffer):
                if preamble_start:
                    self._discard(preamble_start)
                break
            candidate = bytes(self.buffer[preamble_start:end])
            if self.buffer[end - 1] != 0x16:
                self._discard(start + 1)
                continue
            if preamble_start:
                self._discard(preamble_start)
                end -= preamble_start
                candidate = bytes(self.buffer[:end])
            frames.append(candidate)
            del self.buffer[:end]
        return frames


def _decimal(value: Any, label: str) -> Decimal:
    try:
        return Decimal(str(value))
    except InvalidOperation as exc:
        raise ValueError(f"{label}不是有效数字：{value}") from exc


def _byte_order(field: Mapping[str, Any]) -> str:
    order = str(field.get("byte_order", "little")).lower()
    if order not in ("little", "big"):
        raise ValueError(f"字段{field.get('name', '')}的byte_order必须是little或big")
    return order


def _apply_sign_bit(raw: bytearray, field: Mapping[str, Any]) -> bool:
    sign = field.get("sign_bit")
    if not sign:
        return False
    index = int(sign.get("byte", len(raw) - 1))
    mask = int(str(sign.get("mask", "80")), 16)
    if not 0 <= index < len(raw):
        raise ValueError(f"字段{field.get('name', '')}的sign_bit.byte越界")
    negative = bool(raw[index] & mask)
    raw[index] &= ~mask & 0xFF
    return negative


def decode_field(raw_value: bytes, definition: Mapping[str, Any]) -> Any:
    # The 645 point table uses an all-FF field to mean unavailable/invalid data.
    if raw_value and all(value == 0xFF for value in raw_value):
        return str(definition.get("ff_text", "--"))
    kind = str(definition.get("type", "hex")).lower()
    order = _byte_order(definition)
    logical = raw_value[::-1] if order == "little" else raw_value
    if kind == "hex_uint":
        integer = int.from_bytes(raw_value, order, signed=False)  # 规约版本按小端整数还原后统一显示为0xXXXX。
        return f"0x{integer:0{len(raw_value) * 2}X}"
    if kind == "type_descriptor":
        descriptor = int.from_bytes(raw_value, order, signed=False)
        data_type = DESCRIPTOR_DATA_TYPES.get(descriptor & 0x0F, f"保留({descriptor & 0x0F})")
        byte_order = DESCRIPTOR_BYTE_ORDERS.get((descriptor >> 4) & 0x0F, f"保留({(descriptor >> 4) & 0x0F})")
        decimals = (descriptor >> 8) & 0x0F
        return f"{data_type} / {byte_order} / {decimals}位小数 (0x{descriptor:04X})"
    if kind == "bcd_datetime":
        digits = logical.hex().upper()
        if not re.fullmatch(r"\d*", digits):
            raise ValueError(f"字段{definition.get('description', definition.get('name'))}包含非法BCD时间：{digits}")
        pattern = str(definition.get("format", "YYMMDDhhmm"))
        if len(pattern) != len(digits):
            raise ValueError(f"字段{definition.get('description', definition.get('name'))}的时间格式长度不匹配")
        parts = {token: digits[index:index + 2] for token, index in (("YY", pattern.find("YY")), ("MM", pattern.find("MM")), ("DD", pattern.find("DD")), ("hh", pattern.find("hh")), ("mm", pattern.find("mm")), ("ss", pattern.find("ss"))) if index >= 0}
        if definition.get("validate_datetime"):
            try:
                datetime(2000 + int(parts.get("YY", "00")), int(parts.get("MM", "01")),
                         int(parts.get("DD", "01")), int(parts.get("hh", "00")),
                         int(parts.get("mm", "00")), int(parts.get("ss", "00")))
            except ValueError as exc:
                raise ValueError(f"字段{definition.get('description', definition.get('name'))}的日期时间无效：{digits}") from exc
        date = "-".join(parts[token] for token in ("YY", "MM", "DD") if token in parts)
        clock = ":".join(parts[token] for token in ("hh", "mm", "ss") if token in parts)
        return f"{date} {clock}".strip()
    if kind == "bcd":
        mutable = bytearray(logical)
        negative = _apply_sign_bit(mutable, definition)
        digits = mutable.hex().upper()
        if not re.fullmatch(r"\d*", digits):
            raise ValueError(f"字段{definition.get('description', definition.get('name'))}包含非法BCD数字：{digits}")
        decimals = int(definition.get("decimals", 0))
        number = Decimal(int(digits or "0")) / (Decimal(10) ** decimals)
        value: Any = -number if negative else number
    elif kind in ("uint", "unsigned_integer", "enum", "bit_field"):
        value = int.from_bytes(raw_value, order, signed=False)
    elif kind in ("int", "signed_integer"):
        value = int.from_bytes(raw_value, order, signed=True)
    elif kind in ("float32", "float_32", "float64", "float_64"):
        if length := len(raw_value):
            expected = 4 if kind in ("float32", "float_32") else 8
            if length != expected:
                raise ValueError(f"浮点字段长度应为{expected}字节")
        value = struct.unpack(("<" if order == "little" else ">") + ("f" if len(raw_value) == 4 else "d"), raw_value)[0]
    elif kind == "ascii":
        value = raw_value.decode(str(definition.get("encoding", "ascii"))).rstrip("\x00")
    elif kind in ("hex", "raw_bytes"):
        return raw_value.hex().upper()
    else:
        raise ValueError(f"不支持的数据类型：{kind}")

    if kind not in ("enum", "bit_field", "ascii"):
        value = Decimal(value) * _decimal(definition.get("scale", 1), "scale") + _decimal(definition.get("offset", 0), "offset")
    if kind == "enum":
        values = {str(key): text for key, text in definition.get("values", {}).items()}
        return values.get(str(value), f"未知({value})")
    if kind == "bit_field":
        bits = definition.get("bits", {})
        active = [str(text) for bit, text in bits.items() if value & (1 << int(bit))]
        return "、".join(active) if active else "0"
    if isinstance(value, Decimal):
        return format(value, "f")
    return value


def encode_field(value: Any, definition: Mapping[str, Any]) -> bytes:
    kind = str(definition.get("type", "hex")).lower()
    length = int(definition["length"])
    order = _byte_order(definition)
    label = str(definition.get("description", definition.get("name", "字段")))
    if definition.get("allow_ff") and str(value).strip().upper() == "FF":
        return b"\xFF" * length
    if kind == "hex_uint":
        text = str(value).strip()  # 上位机允许用户使用0x0100或0100输入16位规约版本。
        if not re.fullmatch(rf"(?:0[xX])?[0-9A-Fa-f]{{1,{length * 2}}}", text):
            raise ValueError(f"{label}必须是最多{length * 2}位十六进制数")
        integer = int(text, 16)  # 移除可选0x前缀后按十六进制数值解析。
        return integer.to_bytes(length, order, signed=False)  # 根据字段字节序生成00 01形式的小端线上数据。
    if kind == "type_descriptor":
        if isinstance(value, Mapping):
            data_type_text = str(value.get("data_type", "uint_16"))
            byte_order_text = str(value.get("byte_order", "ABCD")).upper()
            decimals = int(value.get("decimals", 0))
        else:
            parts = [part.strip() for part in re.split(r"[,|/]", str(value))]
            if len(parts) != 3:
                raise ValueError(f"{label}应包含数据类型、字节序和小数位数")
            data_type_text, byte_order_text, decimals_text = parts
            byte_order_text = byte_order_text.upper()
            decimals = int(decimals_text)
        type_codes = {text.lower(): code for code, text in DESCRIPTOR_DATA_TYPES.items()}
        order_codes = {text: code for code, text in DESCRIPTOR_BYTE_ORDERS.items()}
        if data_type_text.lower() not in type_codes:
            raise ValueError(f"{label}的数据类型无效：{data_type_text}")
        if byte_order_text not in order_codes:
            raise ValueError(f"{label}的字节序无效：{byte_order_text}")
        if not 0 <= decimals <= 5:
            raise ValueError(f"{label}的小数位必须为0~5")
        descriptor = type_codes[data_type_text.lower()] | (order_codes[byte_order_text] << 4) | (decimals << 8)
        return descriptor.to_bytes(length, order, signed=False)
    if kind == "bcd_datetime":
        digits = re.sub(r"\D", "", str(value))
        pattern = str(definition.get("format", "YYMMDDhhmm"))
        if len(digits) != len(pattern) or len(digits) != length * 2:
            raise ValueError(f"{label}必须按{pattern}填写")
        logical = bytes.fromhex(digits)
        return logical[::-1] if order == "little" else logical
    if kind in ("bcd", "uint", "unsigned_integer", "int", "signed_integer"):
        candidate = _decimal(value, label)
        if "minimum" in definition and candidate < _decimal(definition["minimum"], "minimum"):
            raise ValueError(f"{label}不能小于{definition['minimum']}")
        if ("minimum_nonzero" in definition and candidate != 0 and
                candidate < _decimal(definition["minimum_nonzero"], "minimum_nonzero")):
            raise ValueError(f"{label}非零时不能小于{definition['minimum_nonzero']}")
        if "maximum" in definition and candidate > _decimal(definition["maximum"], "maximum"):
            raise ValueError(f"{label}不能大于{definition['maximum']}")
    if kind == "bcd":
        number = _decimal(value, label)
        negative = number < 0
        number = abs(number)
        number = (number - _decimal(definition.get("offset", 0), "offset")) / _decimal(definition.get("scale", 1), "scale")
        scaled = number * (Decimal(10) ** int(definition.get("decimals", 0)))
        if scaled != scaled.to_integral_value():
            raise ValueError(f"{label}的小数位超过配置限制")
        digits = str(int(scaled)).zfill(length * 2)
        if len(digits) > length * 2:
            raise ValueError(f"{label}超出{length}字节BCD范围")
        logical = bytearray.fromhex(digits)
        if negative:
            sign = definition.get("sign_bit")
            if not sign:
                raise ValueError(f"{label}不允许负数")
            index = int(sign.get("byte", len(logical) - 1))
            logical[index] |= int(str(sign.get("mask", "80")), 16)
        return bytes(logical[::-1] if order == "little" else logical)
    if kind == "enum":
        values = definition.get("values", {})
        reverse = {str(text): int(key) for key, text in values.items()}
        value_text = str(value)  # 枚举输入既可使用界面显示文本，也可使用点表定义的数字键。
        integer = reverse.get(value_text)
        if integer is None and value_text.lstrip("-").isdigit():
            normalized_key = str(int(value_text))  # 兼容旧界面使用01表示枚举1，同时仍按枚举键执行白名单校验。
            if normalized_key in {str(key) for key in values}:  # 数字形式也必须存在于枚举表，禁止绕过波特率等白名单。
                integer = int(normalized_key)
        if integer is None:
            raise ValueError(f"{label}不是有效枚举值")
        return int(integer).to_bytes(length, order, signed=False)
    if kind in ("uint", "unsigned_integer", "bit_field", "int", "signed_integer"):
        number = (_decimal(value, label) - _decimal(definition.get("offset", 0), "offset")) / _decimal(definition.get("scale", 1), "scale")
        if number != number.to_integral_value():
            raise ValueError(f"{label}不能编码为整数")
        return int(number).to_bytes(length, order, signed=kind in ("int", "signed_integer"))
    if kind in ("float32", "float_32", "float64", "float_64"):
        expected = 4 if kind in ("float32", "float_32") else 8
        if length != expected:
            raise ValueError(f"{label}长度必须为{expected}字节")
        return struct.pack(("<" if order == "little" else ">") + ("f" if expected == 4 else "d"), float(value))
    if kind == "ascii":
        raw = str(value).encode(str(definition.get("encoding", "ascii")))
        if len(raw) > length:
            raise ValueError(f"{label}超过{length}字节")
        return raw.ljust(length, b"\x00")
    if kind in ("hex", "raw_bytes"):
        cleaned = re.sub(r"[\s-]", "", str(value))
        if not re.fullmatch(rf"[0-9A-Fa-f]{{{length * 2}}}", cleaned):
            raise ValueError(f"{label}必须是{length * 2}位十六进制字符")
        return bytes.fromhex(cleaned)
    raise ValueError(f"不支持的数据类型：{kind}")


def validate_cross_fields(values: Mapping[str, Any], schema: Mapping[str, Any]) -> None:
    """按结构体声明的跨字段规则校验，规则写在JSON里，新增规则不必改代码。"""
    rules = schema.get("cross_field_rules")
    if not isinstance(rules, list):
        return
    for rule in rules:
        if not isinstance(rule, dict):
            continue
        earlier = str(rule.get("earlier", ""))
        later = str(rule.get("later", ""))
        if earlier not in values or later not in values:
            continue  # 缺字段由encode逐字段报错，这里不重复报。
        try:
            earlier_value = Decimal(str(values[earlier]))
            later_value = Decimal(str(values[later]))
        except (InvalidOperation, ValueError):
            continue  # 非数字由encode_field按字段规则报错。
        if earlier_value >= later_value:
            raise ValueError(str(rule.get("message", f"{earlier}必须早于{later}")))


@dataclass(frozen=True)
class DataIdentifierDefinition:
    di: str
    description: str
    access: str
    read_response: Mapping[str, Any] = field(default_factory=dict)
    write_request: Mapping[str, Any] = field(default_factory=dict)
    category: str = "standard"
    category_description: str = "标准DL/T 645"
    group_id: str = "standard"
    group_description: str = "标准数据标识"
    selector: str = ""
    read_request: Mapping[str, Any] = field(default_factory=dict)


class DataIdentifierRegistry:
    def __init__(self, definitions: Iterable[DataIdentifierDefinition], defaults: Optional[Mapping[str, Any]] = None,
                 categories: Optional[Mapping[str, str]] = None) -> None:
        self.definitions = {item.di: item for item in definitions}
        self.defaults = dict(defaults or {})
        self.categories = dict(categories or {"standard": "标准DL/T 645", "extended": "扩展DL/T 645"})

    @classmethod
    def load(cls, path: Path | str) -> "DataIdentifierRegistry":
        source = Path(path)
        try:
            document = json.loads(source.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise ValueError(f"无法加载数据标识配置 {source}：{exc}") from exc
        if document.get("protocol") != "DLT645-2007":
            raise ValueError("配置文件protocol必须为DLT645-2007")
        category_map = {str(item["id"]): str(item.get("description", item["id"]))
                        for item in document.get("categories", []) if isinstance(item, dict) and "id" in item}
        category_map.setdefault("standard", "标准")
        schemas = document.get("schemas", {})
        if not isinstance(schemas, dict):
            raise ValueError("schemas必须是对象")

        def protocol_library_section() -> Mapping[str, Any]:
            """展开技术规范中的238字节协议库，确保读显示与写输入逐字段一一对应。"""
            fields: list[dict[str, Any]] = [
                {"name": "manufacturer", "description": "基本信息 / 厂家名称", "column_description": "厂家名称", "row_group": "basic", "row_description": "基本信息", "type": "ascii", "length": 32},
                {"name": "protocol_version", "description": "基本信息 / 规约版本", "column_description": "规约版本", "row_group": "basic", "row_description": "基本信息", "type": "hex_uint", "length": 2, "byte_order": "little", "default": "0x0100"},
            ]

            def append_register(prefix: str, description: str, function_description: str = "读功能码") -> None:
                fields.extend((
                    {"name": f"{prefix}_address", "description": f"{description} / 寄存器地址", "column_description": "地址", "row_group": prefix, "row_description": description, "type": "uint", "length": 2, "byte_order": "little", "minimum": 0, "maximum": 65535, "default": 65535},
                    {"name": f"{prefix}_count", "description": f"{description} / 寄存器数量", "column_description": "数量", "row_group": prefix, "row_description": description, "type": "uint", "length": 1, "byte_order": "little", "default": 0},
                    {"name": f"{prefix}_function", "description": f"{description} / {function_description}", "column_description": function_description, "row_group": prefix, "row_description": description, "type": "hex_uint", "length": 1, "byte_order": "little", "default": "0x00"},
                    {"name": f"{prefix}_type", "description": f"{description} / 数据类型、字节序及小数位", "column_description": "数据类型 / 字节序 / 小数位", "row_group": prefix, "row_description": description, "type": "type_descriptor", "length": 2, "byte_order": "little", "default_type": "uint_16", "default_order": "ABCD", "default_decimals": 0},
                ))

            append_register("feature", "特征数据")  # 特征块前6字节与普通读取寄存器块结构一致。
            fields.extend((
                {"name": "feature_lower", "description": "特征数据 / 有效值下限", "column_description": "有效值下限", "row_group": "feature", "row_description": "特征数据", "type": "uint", "length": 4, "byte_order": "little", "minimum": 0, "maximum": 4294967295, "default": 0},
                {"name": "feature_upper", "description": "特征数据 / 有效值上限", "column_description": "有效值上限", "row_group": "feature", "row_description": "特征数据", "type": "uint", "length": 4, "byte_order": "little", "minimum": 0, "maximum": 4294967295, "default": 0},
            ))
            data_points = (
                ("ua", "数据类 / A相电压"), ("ub", "数据类 / B相电压"), ("uc", "数据类 / C相电压"),
                ("ia", "数据类 / A相电流"), ("ib", "数据类 / B相电流"), ("ic", "数据类 / C相电流"),
                ("pa", "数据类 / A相有功功率"), ("pb", "数据类 / B相有功功率"), ("pc", "数据类 / C相有功功率"), ("pt", "数据类 / 总有功功率"),
                ("qa", "数据类 / A相无功功率"), ("qb", "数据类 / B相无功功率"), ("qc", "数据类 / C相无功功率"), ("qt", "数据类 / 总无功功率"),
                ("pfa", "数据类 / A相功率因数"), ("pfb", "数据类 / B相功率因数"), ("pfc", "数据类 / C相功率因数"), ("pft", "数据类 / 总功率因数"),
            )
            for prefix, description in data_points:
                append_register(prefix, description)
            parameter_points = (
                ("device_number", "参数类 / 设备编号"), ("pn", "参数类 / 额定有功功率Pn"),
                ("qn", "参数类 / 额定无功功率Qn"), ("set_voltage", "参数类 / 设定电压"),
                ("output_type", "参数类 / 输出类型"),
            )
            for prefix, description in parameter_points:
                append_register(prefix, description)
            for prefix, description in (("power_on", "控制类 / 开机"), ("power_off", "控制类 / 关机")):
                append_register(prefix, description, "写功能码")
                fields.append({"name": f"{prefix}_default", "description": f"{description} / 默认写入值", "column_description": "默认写入值", "row_group": prefix, "row_description": description, "type": "hex_uint", "length": 2, "byte_order": "little", "default": "0x0000"})
            control_points = (
                ("active_power_control", "控制类 / 有功功率数值调节"),
                ("reactive_power_control", "控制类 / 无功功率数值调节"),
                ("power_factor_control", "控制类 / 功率因数调节"),
                ("active_power_percent_control", "控制类 / 有功功率百分比调节"),
                ("reactive_power_percent_control", "控制类 / 无功功率百分比调节"),
            )
            for prefix, description in control_points:
                append_register(prefix, description, "写功能码")
            append_register("daily_energy", "日发电量")
            if sum(int(field["length"]) for field in fields) != 238:  # 配置代码调整字段时立即阻止生成错误长度的协议报文。
                raise ValueError("协议库展开后的结构长度不是238字节")
            return {"fields": fields}

        def expand_layout(value: Mapping[str, Any]) -> Mapping[str, Any]:
            if value.get("layout") == "inverter_protocol_library":  # 协议库使用代码展开，避免JSON中重复维护135个字段。
                return protocol_library_section()
            return value

        def section(raw: Mapping[str, Any], direct_name: str, reference_name: str) -> Mapping[str, Any]:
            value = raw.get(direct_name, raw.get(reference_name, {}))
            if isinstance(value, str):
                if value not in schemas or not isinstance(schemas[value], dict):
                    raise ValueError(f"结构体{value}不存在")
                return expand_layout(schemas[value])
            if not isinstance(value, dict):
                raise ValueError(f"{direct_name}必须是对象或结构体名称")
            return expand_layout(value)

        def repeated_section(schema: Mapping[str, Any], count: int) -> Mapping[str, Any]:
            if count <= 1:
                return schema
            expanded = dict(schema)
            fields: list[dict[str, Any]] = []
            for inverter_index in range(1, count + 1):
                for original in schema.get("fields", []):
                    copied = dict(original)
                    copied["name"] = f"inverter{inverter_index}_{original['name']}"
                    copied["description"] = f"逆变器{inverter_index}{original.get('description', original['name'])}"
                    fields.append(copied)
            expanded["fields"] = fields
            return expanded

        definitions: list[DataIdentifierDefinition] = []
        seen: set[str] = set()
        for index, raw in enumerate(document.get("data_identifiers", []), 1):
            try:
                di = normalize_di(str(raw["di"]))
                description = str(raw["description"])
                access = str(raw.get("access", "read")).lower()
            except (KeyError, ValueError) as exc:
                raise ValueError(f"第{index}个数据标识配置无效：{exc}") from exc
            if access not in ("read", "write", "read_write"):
                raise ValueError(f"数据标识{di}的access必须为read、write或read_write")
            if di in seen:
                raise ValueError(f"数据标识{di}重复")
            seen.add(di)
            read_request = section(raw, "read_request", "read_request_schema")
            read_response = section(raw, "read_response", "read_schema")
            write_request = section(raw, "write_request", "write_schema")
            for section_name, configured_section in (("read_request", read_request), ("read_response", read_response), ("write_request", write_request)):
                names: set[str] = set()
                for field_index, field_def in enumerate(configured_section.get("fields", []), 1):
                    name = str(field_def.get("name", ""))
                    if not name or name in names:
                        raise ValueError(f"数据标识{di}的{section_name}第{field_index}个字段名称为空或重复")
                    names.add(name)
                    if int(field_def.get("length", 0)) <= 0:
                        raise ValueError(f"数据标识{di}字段{name}的length必须大于0")
            category = str(raw.get("category", "standard"))
            definitions.append(DataIdentifierDefinition(
                di, description, access, read_response, write_request, category,
                category_map.get(category, category), str(raw.get("group_id", "standard")),
                str(raw.get("group_description", "标准数据标识")), str(raw.get("selector", di[-2:])), read_request,
            ))

        for group_index, raw in enumerate(document.get("data_identifier_groups", []), 1):
            try:
                prefix = re.sub(r"[\s-]", "", str(raw["prefix"])).upper()
                if not re.fullmatch(r"[0-9A-F]{6}", prefix):
                    raise ValueError("prefix必须为3字节十六进制")
                group_id = str(raw.get("id", prefix))
                group_description = str(raw["description"])
                category = str(raw.get("category", "extended"))
                access = str(raw.get("access", "read")).lower()
                suffix_config = raw["suffixes"]
                if not isinstance(suffix_config, dict):
                    raise ValueError("suffixes必须是对象")
                suffixes: list[str] = []
                ranges = suffix_config.get("ranges", [])
                if "range" in suffix_config:
                    ranges = [suffix_config["range"], *ranges]
                for configured_range in ranges:
                    start = int(str(configured_range["from"]), 16)
                    end = int(str(configured_range["to"]), 16)
                    if not 0 <= start <= end <= 255:
                        raise ValueError("后缀范围必须在00~FF且起点不大于终点")
                    suffixes.extend(f"{value:02X}" for value in range(start, end + 1))
                suffixes.extend(f"{int(str(value), 16):02X}" for value in suffix_config.get("values", []))
                read_response = section(raw, "read_response", "read_schema")
                write_request = section(raw, "write_request", "write_schema")
                read_request = section(raw, "read_request", "read_request_schema")
            except (KeyError, ValueError, TypeError) as exc:
                raise ValueError(f"第{group_index}个数据标识组配置无效：{exc}") from exc
            labels = {str(key).upper(): str(value) for key, value in suffix_config.get("labels", {}).items()}
            repeat_suffixes = {str(key).upper(): int(value) for key, value in raw.get("repeat_suffixes", {}).items()}
            repeat_read_suffixes = dict(repeat_suffixes)
            repeat_read_suffixes.update({str(key).upper(): int(value) for key, value in raw.get("repeat_read_suffixes", {}).items()})
            repeat_write_suffixes = dict(repeat_suffixes)
            repeat_write_suffixes.update({str(key).upper(): int(value) for key, value in raw.get("repeat_write_suffixes", {}).items()})
            template = str(suffix_config.get("label_template", group_description + "{decimal}"))
            for suffix in dict.fromkeys(suffixes):
                di = prefix + suffix
                if di in seen:
                    raise ValueError(f"数据标识{di}重复")
                seen.add(di)
                description = labels.get(suffix, template.format(decimal=int(suffix, 16), hex=suffix, suffix=suffix))
                item_read_response = repeated_section(read_response, repeat_read_suffixes.get(suffix, 1))
                item_write_request = repeated_section(write_request, repeat_write_suffixes.get(suffix, 1))
                definitions.append(DataIdentifierDefinition(
                    di, description, access, item_read_response, item_write_request, category,
                    category_map.get(category, category), group_id,
                    str(raw.get("display", f"{prefix[:2]} {prefix[2:4]} {prefix[4:]} xx | {group_description}")), suffix,
                    repeated_section(read_request, repeat_read_suffixes.get(suffix, 1)),
                ))
        configured_group_order = document.get("category_group_order", {})
        if configured_group_order and not isinstance(configured_group_order, dict):
            raise ValueError("category_group_order必须是对象")
        category_rank = {category: index for index, category in enumerate(category_map)}
        group_rank = {
            str(category): {str(group_id): index for index, group_id in enumerate(groups)}
            for category, groups in configured_group_order.items()
            if isinstance(groups, list)
        }

        configured_item_order = document.get("group_data_identifier_order", {})
        if configured_item_order and not isinstance(configured_item_order, dict):
            raise ValueError("group_data_identifier_order必须是对象")
        item_rank: dict[str, dict[str, int]] = {}
        for group_id, identifiers in configured_item_order.items():
            if not isinstance(identifiers, list):
                raise ValueError(f"标识组{group_id}的数据标识顺序必须是数组")
            normalized_identifiers = [normalize_di(str(identifier)) for identifier in identifiers]
            if len(normalized_identifiers) != len(set(normalized_identifiers)):
                raise ValueError(f"标识组{group_id}的数据标识顺序存在重复项")
            item_rank[str(group_id)] = {
                data_identifier: index for index, data_identifier in enumerate(normalized_identifiers)
            }

        def definition_order(item: DataIdentifierDefinition) -> tuple[int, int, int]:
            """按类别、标识组及组内显式顺序排列，未配置项稳定追加到对应层级末尾。"""
            category_groups = group_rank.get(item.category, {})
            group_items = item_rank.get(item.group_id, {})
            return (category_rank.get(item.category, len(category_rank)),
                    category_groups.get(item.group_id, len(category_groups)),
                    group_items.get(item.di, len(group_items)))

        definitions.sort(key=definition_order)  # 未配置显式顺序的同组条目仍由Python稳定排序保留原始顺序。
        return cls(definitions, document.get("defaults", {}), category_map)

    def get(self, data_identifier: str) -> Optional[DataIdentifierDefinition]:
        return self.definitions.get(normalize_di(data_identifier))

    def encode(self, data_identifier: str, values: Mapping[str, Any], section: str = "write_request") -> bytes:
        definition = self.get(data_identifier)
        if not definition:
            raise ValueError(f"未配置数据标识{data_identifier}")
        schema = getattr(definition, section)
        if values.get("__all_ff__") is True:  # 整块FF是显式操作，禁止通过单字段FF组合误触发档案删除。
            if not bool(schema.get("allow_all_ff", False)):
                raise ValueError(f"数据标识{definition.di}不支持整块全FF写入")
            payload_length = sum(int(field["length"]) for field in schema.get("fields", []))  # 档案结构当前固定计算为36字节。
            if payload_length <= 0:
                raise ValueError(f"数据标识{definition.di}没有可写数据字段")
            return b"\xFF" * payload_length
        result = bytearray()
        for field_def in schema.get("fields", []):
            name = str(field_def["name"])
            if name not in values:
                raise ValueError(f"缺少字段：{field_def.get('description', name)}")
            result.extend(encode_field(values[name], field_def))
        validate_cross_fields(values, schema)
        return bytes(result)

    def decode(self, data_identifier: str, payload: bytes, section: str = "read_response") -> list[tuple[str, str, str]]:
        definition = self.get(data_identifier)
        if not definition:
            return [("raw", payload.hex().upper(), "")]
        schema = getattr(definition, section)
        fields = schema.get("fields", [])
        expected_length = sum(int(field["length"]) for field in fields)
        if schema.get("strict_length") and len(payload) != expected_length:
            raise ValueError(f"数据标识{definition.di}的数据长度为{len(payload)}字节，应为{expected_length}字节")
        raw_fields: dict[str, bytes] = {}
        offset = 0
        for field_def in fields:
            length = int(field_def["length"])
            raw_fields[str(field_def["name"])] = payload[offset:offset + length]
            offset += length
        result: list[tuple[str, str, str]] = []
        offset = 0
        for field_def in fields:
            length = int(field_def["length"])
            if offset + length > len(payload):
                raise ValueError(f"数据标识{definition.di}的数据不足，字段{field_def.get('description', field_def['name'])}需要{length}字节")
            raw_value = payload[offset:offset + length]
            value = decode_field(raw_value, field_def)
            unit = str(field_def.get("unit", ""))
            if unit_from := field_def.get("unit_from"):
                selector = raw_fields.get(str(unit_from["field"]), b"")
                selector_value = str(int.from_bytes(selector, "little")) if selector else ""
                unit = str(unit_from.get("values", {}).get(selector_value, unit_from.get("unknown", "未知单位")))
            if field_def.get("ff_text") and raw_value and all(byte == 255 for byte in raw_value):
                unit = ""  # 无此信息不是数值，不附加kW、%或次数单位。
            result.append((str(field_def.get("description", field_def["name"])), str(value), unit))
            offset += length
        if offset < len(payload):
            result.append(("未定义尾部数据", payload[offset:].hex().upper(), ""))
        return result

    def decode_edit_values(self, data_identifier: str, payload: bytes) -> dict[str, Any]:
        """把读取数据转换为可再次编码的字段值，供同一数据标识从读切换到写时回填。"""
        definition = self.get(data_identifier)
        is_control_readback = bool(definition and uses_control_readback_cache(definition.di))
        if not definition or (not is_control_readback and payload and all(value == 0xFF for value in payload)):
            return {}  # 未配置数据标识或全FF无效槽位不能覆盖写窗口中的已有内容。
        if is_control_readback and len(payload) != sum(int(field["length"]) for field in definition.read_response["fields"]):
            raise ValueError("控制值回填需要完整数据，不能使用截断或超长数据")
        values: dict[str, Any] = {}
        offset = 0
        for field_def in definition.read_response.get("fields", []):
            length = int(field_def["length"])
            if offset + length > len(payload):
                raise ValueError(f"数据标识{definition.di}的数据不足，不能生成写入回填值")
            raw_value = payload[offset:offset + length]
            name = str(field_def["name"])
            kind = str(field_def.get("type", "hex")).lower()
            if is_control_readback and all(value == 0xFF for value in raw_value):
                values[name] = "FF"  # 编码时由字段length展开为2或4字节，不把无效显示符--用于写入。
            elif name.endswith("_address"):
                values[name] = str(int.from_bytes(raw_value, _byte_order(field_def), signed=False))  # FFFF不支持地址仍以十进制65535无损回填。
            elif kind == "hex_uint":
                integer = int.from_bytes(raw_value, _byte_order(field_def), signed=False)  # FFFF寄存器地址在编辑缓存中必须保留，不能转换成“--”。
                values[name] = f"0x{integer:0{length * 2}X}"
            elif kind == "type_descriptor":
                descriptor = int.from_bytes(raw_value, _byte_order(field_def), signed=False)
                values[name] = {
                    "data_type": DESCRIPTOR_DATA_TYPES.get(descriptor & 0x0F, f"保留({descriptor & 0x0F})"),
                    "byte_order": DESCRIPTOR_BYTE_ORDERS.get((descriptor >> 4) & 0x0F, f"保留({(descriptor >> 4) & 0x0F})"),
                    "decimals": str((descriptor >> 8) & 0x0F),
                }
            elif kind in ("hex", "raw_bytes"):
                values[name] = raw_value.hex().upper()
            else:
                values[name] = str(decode_field(raw_value, field_def))
            offset += length
        return values
