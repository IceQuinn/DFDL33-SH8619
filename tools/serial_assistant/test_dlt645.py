import tempfile
import unittest
from datetime import datetime
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

from dlt645 import (
    DLT645StreamParser,
    DataIdentifierDefinition,
    DataIdentifierRegistry,
    add_33,
    build_broadcast_time_sync,
    build_frame,
    build_read_address,
    build_read_data,
    build_write_address,
    build_write_data,
    decode_address,
    encode_address,
    encode_di,
    encode_field,
    decode_field,
    parse_frame,
    subtract_33,
)
from app import SerialAssistant, load_settings, save_settings, saved_choice


CONFIG_PATH = Path(__file__).with_name("dlt645_data_identifiers.json")


class DLT645Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.registry = DataIdentifierRegistry.load(CONFIG_PATH)

    def test_address_byte_order(self):
        encoded = encode_address("123456789012")
        self.assertEqual(encoded, bytes.fromhex("12 90 78 56 34 12"))
        self.assertEqual(decode_address(encoded), "123456789012")

    def test_add_and_subtract_33_round_trip(self):
        clear = bytes.fromhex("00 01 FE FF")
        self.assertEqual(subtract_33(add_33(clear)), clear)

    def test_read_address_request(self):
        frame = build_read_address(4)
        self.assertEqual(frame, bytes.fromhex("FE FE FE FE 68 AA AA AA AA AA AA 68 13 00 DF 16"))
        result = parse_frame(frame)
        self.assertTrue(result.valid)
        self.assertEqual(result.operation, "读通信地址")
        self.assertEqual(result.direction, "主机→从机")

    def test_broadcast_time_sync_request(self):
        """核对广播地址、控制码、六字节BCD线序、加0x33和CS，以及日志中的实际校时时间。"""
        local_time = datetime(2026, 9, 14, 15, 26, 37)  # 固定时间用于独立核对每个线上字节。
        frame = build_broadcast_time_sync(local_time, preamble=4)
        self.assertEqual(frame, bytes.fromhex("FE FE FE FE 68 AA AA AA AA AA AA 68 08 06 6A 59 48 47 3C 59 C1 16"))
        result = parse_frame(frame)
        self.assertTrue(result.valid)
        self.assertEqual(result.address, "AAAAAAAAAAAA")
        self.assertEqual(result.control, 0x08)
        self.assertEqual(result.operation, "广播校时")
        self.assertEqual(result.direction, "主机→从机")
        self.assertIsNone(result.data_identifier)  # 广播校时不携带数据标识、密码或操作者代码。
        self.assertEqual(result.payload, bytes.fromhex("37 26 15 14 09 26"))
        self.assertEqual(result.decoded_values, (("校时时间", "2026-09-14 15:26:37", ""),))
        self.assertIn("不返回应答", result.detail)

    def test_broadcast_time_sync_uses_local_clock_and_year_limits(self):
        """默认使用电脑本地时钟，允许2000～2099年并保留合法闰日。"""
        local_time = datetime(2000, 2, 29, 23, 59, 59)  # 2000年是合法闰年，不能按普通年份误拒绝。
        with patch("dlt645.datetime") as clock:
            clock.now.return_value = local_time
            frame = build_broadcast_time_sync()
            clock.now.assert_called_once_with()
        self.assertEqual(parse_frame(frame).payload, bytes.fromhex("59 59 23 29 02 00"))
        self.assertTrue(parse_frame(build_broadcast_time_sync(datetime(2099, 12, 31))).valid)
        for year in (1999, 2100):
            with self.subTest(year=year):
                with self.assertRaises(ValueError):
                    build_broadcast_time_sync(datetime(year, 1, 1))  # 两位年份不能准确表示范围外年份。

    def test_broadcast_time_sync_rejects_invalid_received_time(self):
        """收到的校时报文必须包含完整合法BCD日期和时间，结构异常记录应判为无效。"""
        invalid_payloads = (b"", bytes.fromhex("00 00 00 30 02 26"),
                            bytes.fromhex("00 60 12 14 09 26"), bytes.fromhex("00 00 12 14 09 FA"))  # 分别覆盖长度、非法日期、时间范围和BCD编码。
        for payload in invalid_payloads:
            with self.subTest(payload=payload):
                result = parse_frame(build_frame("AAAAAAAAAAAA", 0x08, payload))
                self.assertFalse(result.valid)
                self.assertTrue(result.checksum_ok)  # 测试业务结构错误，而不是依赖CS错误来拒绝报文。

    def test_broadcast_time_sync_button_refreshes_time_before_sending(self):
        """直接校时重新取本地时间，不能发送之前预览的旧时间，也不能改变单播通信地址。"""
        preview_time = datetime(2026, 9, 14, 23, 59, 59)  # 跨日案例同时验证重新取时和日期切换。
        send_time = datetime(2026, 9, 15, 0, 0, 0)
        window = SimpleNamespace(dlt_preamble_var=Mock(), dlt_sync_time_var=Mock(), dlt_address_var=Mock(),
                                 _set_dlt_generated=Mock(), _send_bytes=Mock())  # 使用无GUI替身验证按钮逻辑，不打开窗口或实际串口。
        window.dlt_preamble_var.get.return_value = 4
        with patch("app.datetime") as clock:
            clock.now.side_effect = (preview_time, send_time)
            SerialAssistant.generate_dlt_broadcast_time_sync(window)
            window._send_bytes.assert_not_called()  # 生成按钮只能预览，不允许实际发送。
            SerialAssistant.generate_dlt_broadcast_time_sync(window, send=True)
            self.assertEqual(clock.now.call_count, 2)
        window._send_bytes.assert_called_once_with(build_broadcast_time_sync(send_time, 4))
        self.assertEqual(window._set_dlt_generated.call_count, 2)
        window.dlt_address_var.set.assert_not_called()  # 广播地址只用于组帧，不能覆盖用户正在使用的通信地址。
        self.assertIn("已发送：2026-09-15 00:00:00", window.dlt_sync_time_var.set.call_args.args[0])

    def test_broadcast_time_sync_button_reports_send_error(self):
        """设备串口未打开等发送错误必须显示失败，不得把仅生成的报文提示为已发送。"""
        window = SimpleNamespace(dlt_preamble_var=Mock(), dlt_sync_time_var=Mock(),
                                 _set_dlt_generated=Mock(), _send_bytes=Mock(side_effect=RuntimeError("请先打开设备串口")))  # 模拟现有发送接口拒绝未连接设备。
        window.dlt_preamble_var.get.return_value = 4
        with patch("app.messagebox.showerror") as error_dialog:
            SerialAssistant.generate_dlt_broadcast_time_sync(window, send=True)
            error_dialog.assert_called_once_with("广播校时失败", "请先打开设备串口")
        self.assertTrue(window.dlt_sync_time_var.set.call_args.args[0].startswith("已生成："))

    def test_write_address_request(self):
        frame = build_write_address("123456789012", 4)
        result = parse_frame(frame)
        self.assertTrue(result.valid)
        self.assertEqual(result.operation, "写通信地址")
        self.assertEqual(result.address, "AAAAAAAAAAAA")
        self.assertEqual(result.payload, encode_address("123456789012"))
        self.assertIn("新通信地址=123456789012", result.detail)

    def test_write_address_rejects_non_device_addresses(self):
        for address in ("AAAAAAAAAAAA", "999999999999"):
            with self.subTest(address=address):
                with self.assertRaises(ValueError):
                    build_write_address(address)

    def test_read_response_is_decoded_from_registry(self):
        clear = encode_di("02010100") + bytes.fromhex("05 22")
        frame = build_frame("123456789012", 0x91, clear)
        result = parse_frame(frame, self.registry)
        self.assertTrue(result.valid)
        self.assertEqual(result.data_identifier, "02010100")
        self.assertEqual(result.decoded_values, (("A相电压", "220.5", "V"),))

    def test_given_time_load_record_request_and_empty_response(self):
        definition = self.registry.get("06000001")
        self.assertIsNotNone(definition)
        self.assertEqual(definition.category, "standard")
        self.assertEqual(definition.group_id, "converter_curve")

        request_payload = self.registry.encode(
            "06000001", {"record_count": "2", "start_time": "26-10-13 14:30"}, "read_request"
        )
        self.assertEqual(request_payload, bytes.fromhex("02 30 14 13 10 26"))
        request = parse_frame(build_read_data(
            "123456789012", "06000001", request_payload=request_payload
        ), self.registry)
        self.assertTrue(request.valid)
        self.assertEqual(request.payload, request_payload)
        self.assertEqual(request.decoded_values, (
            ("负荷记录块数", "2", ""), ("起始时间", "26-10-13 14:30", ""),
        ))

        response = parse_frame(build_frame(
            "123456789012", 0x91, encode_di("06000001")
        ), self.registry)
        self.assertTrue(response.valid)
        self.assertEqual(response.payload, b"")
        self.assertIn("正常空应答", response.detail)

    def test_write_request_uses_hidden_security_defaults(self):
        payload = self.registry.encode("04E60801", {"active_power_percentage_adjustment": "50.0"})
        frame = build_write_data("123456789012", "04E60801", payload)
        result = parse_frame(frame, self.registry)
        self.assertTrue(result.valid)
        self.assertEqual(result.operation, "写数据")
        self.assertEqual(result.data_identifier, "04E60801")
        self.assertEqual(result.payload, payload)

    def test_standard_location_read_and_write_codec(self):
        values = {"longitude": "114.3999", "latitude": "30.4456", "altitude": "12.34"}
        payload = self.registry.encode("0400040F", values)
        self.assertEqual(payload, bytes.fromhex("99 39 14 01 56 44 30 00 34 12 00"))
        self.assertEqual(
            self.registry.decode("0400040F", payload),
            [("经度", "114.3999", "°"), ("纬度", "30.4456", "°"), ("高度", "12.34", "m")],
        )
        definition = self.registry.get("0400040F")
        self.assertEqual(definition.category, "standard")
        self.assertEqual(definition.access, "read_write")

    def test_standard_location_rejects_invalid_coordinates(self):
        with self.assertRaises(ValueError):
            self.registry.encode("0400040F", {"longitude": "180.0001", "latitude": "30", "altitude": "0"})
        with self.assertRaises(ValueError):
            self.registry.encode("0400040F", {"longitude": "120", "latitude": "90.0001", "altitude": "0"})

    def test_manufacturer_firmware_version_is_fixed_ascii(self):
        definition = self.registry.get("04800001")
        self.assertEqual(definition.category, "standard")
        self.assertEqual(definition.access, "read")
        payload = b"1.0.0.65 26-09-11" + bytes(32 - len("1.0.0.65 26-09-11"))
        self.assertEqual(len(payload), 32)
        self.assertEqual(self.registry.decode("04800001", payload),
                         [("厂家软件版本号", "1.0.0.65 26-09-11", "")])

    def test_serial_parameter_identifiers_and_codec(self):
        for suffix in range(7):
            definition = self.registry.get(f"040008{suffix:02X}")
            self.assertIsNotNone(definition)
            self.assertEqual(definition.category, "other")
            self.assertEqual(definition.access, "read_write")
        self.assertIsNone(self.registry.get("04000807"))

        payload = self.registry.encode("04000800", {"baud_rate": "9600", "check_format": "8,E,1"})
        self.assertEqual(payload, bytes.fromhex("80 25 00 00 03"))
        self.assertEqual(self.registry.decode("04000800", payload),
                         [("波特率（重启生效）", "9600", ""), ("校验格式（重启生效）", "8,E,1", "")])
        for suffix in range(7):
            for check, code in (("8,N,1", 1), ("8,O,1", 2), ("8,E,1", 3)):
                di = f"040008{suffix:02X}"
                with self.subTest(di=di, check=check):
                    values = {"baud_rate": "115200", "check_format": check}
                    payload = self.registry.encode(di, values)
                    self.assertEqual(payload, bytes.fromhex("00 C2 01 00") + bytes([code]))
                    self.assertEqual(self.registry.decode_edit_values(di, payload), values)
                    self.assertEqual(self.registry.decode(di, payload)[0][1], "115200")
        for invalid in ("1200", "57600", "230400"):
            with self.assertRaises(ValueError):
                self.registry.encode("04000800", {"baud_rate": invalid, "check_format": "8,N,1"})
        with self.assertRaises(ValueError):
            self.registry.encode("04000800", {"baud_rate": "9600", "check_format": "8,N,2"})

    def test_poll_interval_and_device_actions(self):
        self.assertEqual(self.registry.encode("04000900", {"interval_seconds": "0"}), bytes.fromhex("00 00"))
        payload = self.registry.encode("04000900", {"interval_seconds": "3600"})
        self.assertEqual(payload, bytes.fromhex("00 36"))
        self.assertEqual(self.registry.decode("04000900", payload), [("全局周期抄读时间", "3600", "s")])
        for invalid_value in ("4", "3601"):
            with self.subTest(value=invalid_value):
                with self.assertRaises(ValueError):
                    self.registry.encode("04000900", {"interval_seconds": invalid_value})

        for data_identifier in ("04000A00", "04000B00", "04000C00", "04000D00"):
            definition = self.registry.get(data_identifier)
            self.assertEqual(definition.category, "other")
            self.assertEqual(definition.access, "read_write" if data_identifier == "04000D00" else "write")
            self.assertEqual(self.registry.encode(data_identifier, {"action_value": "1"}), bytes.fromhex("01"))
            with self.assertRaises(ValueError):
                self.registry.encode(data_identifier, {"action_value": "0"})

    def test_ble_monitor_switch_round_trip(self):
        """04000E00蓝牙监听开关：读写均为1字节，1开启监听并在60秒后自动关闭，0关闭监听。"""
        definition = self.registry.get("04000E00")
        self.assertEqual(definition.category, "other")
        self.assertEqual(definition.group_id, "device_maintenance")
        self.assertEqual(definition.description, "蓝牙监听开关（读状态，写1开启，写0关闭）")
        self.assertEqual(definition.access, "read_write")
        field = definition.write_request["fields"][0]
        self.assertEqual(field["name"], "monitor_state")
        self.assertEqual(field["type"], "bcd")
        self.assertEqual(field["length"], 1)
        self.assertEqual(field["default"], "1")

        self.assertEqual(self.registry.encode("04000E00", {"monitor_state": "1"}), bytes.fromhex("01"))
        self.assertEqual(self.registry.encode("04000E00", {"monitor_state": "0"}), bytes.fromhex("00"))
        self.assertEqual(self.registry.decode("04000E00", b"\x01"), [(field["description"], "1", "")])
        self.assertEqual(self.registry.decode("04000E00", b"\x00"), [(field["description"], "0", "")])
        for invalid_value in ("2", "9"):
            with self.subTest(value=invalid_value):
                with self.assertRaisesRegex(ValueError, "不能大于1"):
                    self.registry.encode("04000E00", {"monitor_state": invalid_value})

        payload = self.registry.encode("04000E00", {"monitor_state": "1"})  # 固件要求业务数据恰好一字节01。
        frame = build_write_data("000102030405", "04000E00", payload, preamble=4)
        result = parse_frame(frame, self.registry)
        self.assertTrue(result.valid)
        self.assertEqual(result.data_identifier, "04000E00")

    def test_voltage_over_limit_setting_round_trip(self):
        """04E63002电压越限事件触发限值：越限值NNN.N两字节定点0.1V，判定持续时间NNNNNN三字节秒。"""
        definition = self.registry.get("04E63002")
        self.assertEqual(definition.category, "parameter")
        self.assertEqual(definition.group_id, "voltage_over_limit_setting")
        self.assertEqual(definition.access, "read_write")

        payload = self.registry.encode("04E63002", {"over_limit_setting": "231.0", "over_limit_delay_seconds": "3"})
        self.assertEqual(payload, bytes.fromhex("10 23 03 00 00"))  # 2310低字节在前，3秒三字节BCD。
        self.assertEqual(
            self.registry.decode("04E63002", payload),
            [("越限条件发生限值", "231", "V"), ("越限条件判定持续时间", "3", "s")],
        )

        maximum = self.registry.encode(
            "04E63002", {"over_limit_setting": "999.9", "over_limit_delay_seconds": "999999"}
        )
        self.assertEqual(maximum, bytes.fromhex("99 99 99 99 99"))
        for invalid_values in (
            {"over_limit_setting": "0", "over_limit_delay_seconds": "3"},      # 0会让越限判定恒成立
            {"over_limit_setting": "1000", "over_limit_delay_seconds": "3"},   # 超出两字节BCD
            {"over_limit_setting": "231.0", "over_limit_delay_seconds": "1000000"},
        ):
            with self.subTest(values=invalid_values):
                with self.assertRaises(ValueError):
                    self.registry.encode("04E63002", invalid_values)

    def test_comm_err_limit_round_trip(self):
        """04E63001通信异常事件触发限值：hhmmss起始三字节、hhmmss结束三字节、NNNN间隔两字节（单位分钟）、NN日最大次数一字节。"""
        definition = self.registry.get("04E63001")
        self.assertEqual(definition.category, "parameter")
        self.assertEqual(definition.group_id, "comm_err_limit")
        self.assertEqual(definition.access, "read_write")

        payload = self.registry.encode(
            "04E63001",
            {"start_hhmmss": "80000", "end_hhmmss": "170000", "interval_minutes": "5", "daily_max_count": "3"},
        )
        self.assertEqual(payload, bytes.fromhex("00 00 08 00 00 17 05 00 03"))  # 08:00:00、17:00:00、5分钟、3次
        self.assertIn("起始时刻必须早于结束时刻", definition.write_request["description"])  # 跨字段规则由上位机与固件两侧共同约束。
        self.assertEqual(
            self.registry.decode("04E63001", payload),
            [
                ("监测起始时间（08:00:00写作80000）", "80000", ""),
                ("监测结束时间（17:00:00写作170000）", "170000", ""),
                ("监测间隔（0为关闭异常统计，单位分钟，两字节BCD上限9999分钟）", "5", "min"),
                ("日发生最大次数（0为不限制，一字节BCD上限99）", "3", "次"),
            ],
        )

        maximum = self.registry.encode(
            "04E63001",
            {"start_hhmmss": "0", "end_hhmmss": "235959", "interval_minutes": "9999", "daily_max_count": "99"},
        )
        self.assertEqual(maximum, bytes.fromhex("00 00 00 59 59 23 99 99 99"))  # 起始取一天内最早、结束取最晚，间隔与次数取BCD满位
        for invalid_values in (
            {"start_hhmmss": "240000", "end_hhmmss": "170000", "interval_minutes": "5", "daily_max_count": "3"},
            {"start_hhmmss": "80000", "end_hhmmss": "170000", "interval_minutes": "10000", "daily_max_count": "3"},
            {"start_hhmmss": "80000", "end_hhmmss": "170000", "interval_minutes": "5", "daily_max_count": "100"},
        ):
            with self.subTest(values=invalid_values):
                with self.assertRaises(ValueError):
                    self.registry.encode("04E63001", invalid_values)

    def test_comm_err_limit_rejects_empty_or_reversed_window(self):
        """起始必须早于结束：反向区间与零长度窗口都不得写入，固件侧同一规则返回写值错误。"""
        for invalid_values in (
            {"start_hhmmss": "170000", "end_hhmmss": "80000", "interval_minutes": "5", "daily_max_count": "3"},
            {"start_hhmmss": "80000", "end_hhmmss": "80000", "interval_minutes": "5", "daily_max_count": "3"},
        ):
            with self.subTest(values=invalid_values):
                with self.assertRaisesRegex(ValueError, "起始时刻必须早于结束时刻"):
                    self.registry.encode("04E63001", invalid_values)

    def test_voltage_calibration_write_request(self):
        """电压校准位于扩展设备维护类别，只允许写1，报文沿用标准密码及操作者代码字段。"""
        definition = self.registry.get("04000D00")  # 核对上位机与固件一致使用04000D00，而不是相邻维护命令。
        self.assertEqual(definition.description, "电压校准（读系数，写1执行）")
        self.assertEqual(definition.group_id, "device_maintenance")
        self.assertEqual(definition.access, "read_write")
        self.assertEqual(definition.read_response["fields"][0]["type"], "float32")
        self.assertEqual(definition.write_request["fields"][0]["default"], "1")
        payload = self.registry.encode("04000D00", {"action_value": "1"})  # 校准业务数据必须恰好一字节01。
        frame = build_write_data("000102030405", "04000D00", payload, preamble=4)
        result = parse_frame(frame, self.registry)
        self.assertTrue(result.valid)
        self.assertEqual(result.control, 0x14)
        self.assertEqual(result.data_identifier, "04000D00")
        self.assertEqual(result.payload, b"\x01")
        self.assertEqual(result.clear_data, bytes.fromhex("00 0D 00 04") + bytes(8) + b"\x01")  # DI四字节、安全字段八字节和业务一字节不能缺失。
        for invalid_value in ("0", "2", "FF"):
            with self.subTest(value=invalid_value):
                with self.assertRaises(ValueError):
                    self.registry.encode("04000D00", {"action_value": invalid_value})  # 不允许其他数值或FF触发校准。

    def test_voltage_calibration_read_coefficient(self):
        # 1.0和6422.9287109375的IEEE754小端编码，验证字节序及4字节读长度。
        for payload, expected in ((bytes.fromhex("00 00 80 3F"), 1.0),
                                  (bytes.fromhex("6E B7 C8 45"), 6422.9287109375)):
            with self.subTest(payload=payload):
                values = self.registry.decode("04000D00", payload)
                self.assertEqual(values[0][0], "电压校准系数")
                self.assertAlmostEqual(float(values[0][1]), expected, places=3)
                frame = build_frame("000000000012", 0x91, encode_di("04000D00") + payload)
                self.assertEqual(frame[9], 8)
                parsed = parse_frame(frame, self.registry)
                self.assertTrue(parsed.valid)
                self.assertEqual(parsed.payload, payload)
        request = parse_frame(build_read_data("000000000012", "04000D00"), self.registry)
        self.assertTrue(request.valid)
        self.assertEqual(request.data_identifier, "04000D00")

    def test_forward_active_total_energy(self):
        definition = self.registry.get("00010000")
        self.assertEqual(definition.category, "standard")
        self.assertEqual(definition.access, "read")
        self.assertEqual(self.registry.decode("00010000", bytes(4)),
                         [("正向有功总电能", "0", "kWh")])
        request = parse_frame(build_read_data("000000000012", "00010000"), self.registry)
        self.assertTrue(request.valid)
        self.assertEqual(request.data_identifier, "00010000")
        response = build_frame("000000000012", 0x91, encode_di("00010000") + bytes(4))
        self.assertEqual(response[9], 8)
        self.assertEqual(response[14:18], bytes([0x33]) * 4)
        parsed = parse_frame(response, self.registry)
        self.assertTrue(parsed.valid)
        self.assertEqual(parsed.payload, bytes(4))
        self.assertIsNotNone(self.registry.get("0001FF00"))

    def test_active_energy_items_and_blocks(self):
        for direction, label in ((1, "正向"), (2, "反向")):
            names = [f"{label}有功总电能"] + [f"{label}有功费率{tariff}电能" for tariff in range(1, 5)]
            for tariff, name in enumerate(names):
                di = f"000{direction}0{tariff}00"
                with self.subTest(di=di):
                    definition = self.registry.get(di)
                    self.assertEqual(definition.category, "standard")
                    self.assertEqual(definition.access, "read")
                    self.assertEqual(self.registry.decode(di, bytes(4)), [(name, "0", "kWh")])
                    request = parse_frame(build_read_data("000000000012", di), self.registry)
                    self.assertTrue(request.valid)
                    self.assertEqual(request.data_identifier, di)
                    response = build_frame("000000000012", 0x91, encode_di(di) + bytes(4))
                    self.assertEqual(response[9], 8)
                    self.assertTrue(parse_frame(response, self.registry).valid)
            di = f"000{direction}FF00"
            with self.subTest(di=di):
                definition = self.registry.get(di)
                self.assertEqual(definition.category, "standard")
                self.assertEqual(definition.access, "read")
                self.assertEqual(sum(field["length"] for field in definition.read_response["fields"]), 20)
                self.assertEqual(self.registry.decode(di, bytes(20)), [(name, "0", "kWh") for name in names])
                # 不同数值验证总电能与4个费率的解析顺序，避免全零掩盖字段错位。
                values = b"".join(bytes([value, 0, 0, 0]) for value in (0x01, 0x02, 0x03, 0x04, 0x05))
                self.assertEqual(self.registry.decode(di, values),
                                 [(name, f"0.0{index}", "kWh") for index, name in enumerate(names, 1)])
                response = build_frame("000000000012", 0x91, encode_di(di) + bytes(20))
                self.assertEqual(response[9], 24)
                self.assertEqual(response[14:34], bytes([0x33]) * 20)
                parsed = parse_frame(response, self.registry)
                self.assertTrue(parsed.valid)
                self.assertEqual(parsed.payload, bytes(20))

    def test_other_identifiers_are_read_only_and_decode_expected_values(self):
        self.assertEqual(self.registry.categories["other"], "其他类")

        energy_block = self.registry.get("0001FF00")
        self.assertEqual(energy_block.category, "standard")
        self.assertEqual(energy_block.access, "read")
        self.assertEqual(self.registry.decode("0001FF00", bytes(20)),
                         [("正向有功总电能", "0", "kWh")] +
                         [(f"正向有功费率{tariff}电能", "0", "kWh") for tariff in range(1, 5)])
        energy_frame = build_frame("000000000012", 0x91,
                                   encode_di("0001FF00") + bytes(20))
        self.assertEqual(energy_frame[9], 24)
        self.assertTrue(parse_frame(energy_frame, self.registry).valid)

        voltage_block = self.registry.get("0201FF00")
        self.assertEqual(voltage_block.access, "read")
        self.assertEqual(voltage_block.category, "standard")
        self.assertEqual(voltage_block.group_id, "converter_realtime")
        self.assertEqual(self.registry.decode("0201FF00", bytes.fromhex("00 22 FF FF FF FF")),
                         [("A相电压", "220", "V"), ("B相电压", "--", "V"), ("C相电压", "--", "V")])
        voltage_frame = build_frame("000000000012", 0x91,
                                    encode_di("0201FF00") + bytes.fromhex("00 22 FF FF FF FF"))
        self.assertEqual(voltage_frame[9], 10)
        self.assertTrue(parse_frame(voltage_frame, self.registry).valid)

        standard_measurement_blocks = {
            "0202FF00": (
                bytes(3) + b"\xFF" * 6,
                [("A相电流", "0", "A"), ("B相电流", "--", "A"), ("C相电流", "--", "A")],
            ),
            "0203FF00": (
                bytes(6) + b"\xFF" * 6,
                [("瞬时总有功功率", "0", "kW"), ("瞬时A相有功功率", "0", "kW"),
                 ("瞬时B相有功功率", "--", "kW"), ("瞬时C相有功功率", "--", "kW")],
            ),
            "0204FF00": (
                bytes(6) + b"\xFF" * 6,
                [("瞬时总无功功率", "0", "kvar"), ("瞬时A相无功功率", "0", "kvar"),
                 ("瞬时B相无功功率", "--", "kvar"), ("瞬时C相无功功率", "--", "kvar")],
            ),
            "0205FF00": (
                bytes(6) + b"\xFF" * 6,
                [("瞬时总视在功率", "0", "kVA"), ("瞬时A相视在功率", "0", "kVA"),
                 ("瞬时B相视在功率", "--", "kVA"), ("瞬时C相视在功率", "--", "kVA")],
            ),
            "0206FF00": (
                bytes(4) + b"\xFF" * 4,
                [("总功率因数", "0", ""), ("A相功率因数", "0", ""),
                 ("B相功率因数", "--", ""), ("C相功率因数", "--", "")],
            ),
        }
        for data_identifier, (payload, expected_fields) in standard_measurement_blocks.items():
            with self.subTest(data_identifier=data_identifier):
                definition = self.registry.get(data_identifier)
                self.assertEqual(definition.category, "standard")
                self.assertEqual(definition.group_id, "converter_realtime")
                self.assertEqual(definition.access, "read")
                self.assertEqual(sum(field["length"] for field in definition.read_response["fields"]), len(payload))
                self.assertEqual(self.registry.decode(data_identifier, payload), expected_fields)
                frame = build_frame("000000000012", 0x91, encode_di(data_identifier) + payload)
                self.assertEqual(frame[9], 4 + len(payload))
                self.assertTrue(parse_frame(frame, self.registry).valid)

        actual_value_identifiers = ("02010100", "06100101")
        for data_identifier in actual_value_identifiers:
            definition = self.registry.get(data_identifier)
            self.assertEqual(definition.category, "standard")
            self.assertEqual(definition.access, "read")
            self.assertEqual(self.registry.decode(data_identifier, bytes.fromhex("00 22")),
                             [("A相电压", "220", "V")])

        zero_value_identifiers = (
            "02020100", "02030000", "02030100", "02040000", "02040100",
            "02050000", "02050100", "02060000", "02060100", "02800001",
            "05060101", "05060201", "06100201", "06100300", "06100301",
            "06100400", "06100401", "06100500", "06100501", "06100601",
            "06100602", "06100603", "06100604", "06100701", "06100702",
            "06100703", "06100704",
        )
        for data_identifier in zero_value_identifiers:
            definition = self.registry.get(data_identifier)
            payload_length = sum(int(field["length"]) for field in definition.read_response["fields"])
            self.assertEqual(definition.category, "standard")
            self.assertEqual(definition.access, "read")
            self.assertTrue(all(value == "0" for _name, value, _unit in
                                self.registry.decode(data_identifier, bytes(payload_length))))

        for data_identifier in ("061006FF", "061007FF"):
            definition = self.registry.get(data_identifier)
            self.assertEqual(definition.category, "standard")
            self.assertEqual(len(definition.read_response["fields"]), 4)
            self.assertEqual(sum(int(field["length"]) for field in definition.read_response["fields"]), 16)
            self.assertTrue(all(value == "0" for _name, value, _unit in
                                self.registry.decode(data_identifier, bytes(16))))

        for data_identifier in ("04000101", "04000102"):
            definition = self.registry.get(data_identifier)
            self.assertEqual(definition.category, "standard")
            self.assertEqual(definition.access, "read")
            self.assertEqual(definition.write_request, {})

        curve_blocks = {
            "061001FF": bytes.fromhex("00 22 FF FF FF FF"),
            "061002FF": bytes(3) + b"\xFF" * 6,
            "061003FF": bytes(6) + b"\xFF" * 6,
            "061004FF": bytes(6) + b"\xFF" * 6,
            "061005FF": bytes(4) + b"\xFF" * 4,
        }
        for data_identifier, payload in curve_blocks.items():
            with self.subTest(data_identifier=data_identifier):
                definition = self.registry.get(data_identifier)
                self.assertEqual(definition.category, "standard")
                self.assertEqual(definition.group_id, "converter_curve")
                self.assertEqual(sum(int(field["length"]) for field in definition.read_response["fields"]),
                                 len(payload))
                decoded = self.registry.decode(data_identifier, payload)
                self.assertTrue(all(value != "--" for _name, value, _unit in decoded[:1 if data_identifier[4:6] in ("01", "02") else 2]))
                self.assertTrue(all(value == "--" for _name, value, _unit in decoded[1 if data_identifier[4:6] in ("01", "02") else 2:]))
                frame = build_frame("000000000012", 0x91, encode_di(data_identifier) + payload)
                self.assertTrue(parse_frame(frame, self.registry).valid)

    def test_vendor_write_format_can_omit_security_fields(self):
        registry = DataIdentifierRegistry(
            [DataIdentifierDefinition("F1000001", "厂商写入", "write", {}, {
                "fields": [{"name": "value", "type": "uint", "length": 2, "byte_order": "little"}]
            })],
            {"write_include_security": False},
        )
        payload = registry.encode("F1000001", {"value": 0x1234})
        frame = build_write_data(
            "123456789012", "F1000001", payload, include_security=False
        )
        result = parse_frame(frame, registry)
        self.assertTrue(result.valid)
        self.assertEqual(result.payload, bytes.fromhex("34 12"))

    def test_abnormal_response(self):
        frame = build_frame("123456789012", 0xD1, b"\x04")
        result = parse_frame(frame, self.registry)
        self.assertTrue(result.valid)
        self.assertTrue(result.abnormal)
        self.assertIn("密码错误", result.error_text)

    def test_bad_checksum(self):
        frame = bytearray(build_read_data("123456789012", "02010100"))
        frame[-2] ^= 0x01
        result = parse_frame(bytes(frame), self.registry)
        self.assertFalse(result.valid)
        self.assertFalse(result.checksum_ok)

    def test_non_bcd_meter_address_is_invalid(self):
        frame = bytearray(build_frame("123456789012", 0x93))
        frame[1] = 0xFA
        frame[-2] = sum(frame[:-2]) & 0xFF
        result = parse_frame(bytes(frame))
        self.assertFalse(result.valid)
        self.assertIn("不是有效BCD", result.detail)

    def test_stream_parser_handles_preamble_fragmentation_and_sticky_frames(self):
        first = build_read_data("123456789012", "02010100", preamble=4)
        second = build_frame("123456789012", 0x93)
        parser = DLT645StreamParser()
        self.assertEqual(parser.feed(first[:7]), [])
        self.assertEqual(parser.take_unparsed(), b"")
        frames = parser.feed(first[7:] + second)
        self.assertEqual(frames, [first, second])

    def test_stream_parser_exposes_noise_and_partial_frames(self):
        parser = DLT645StreamParser()
        valid = build_frame("123456789012", 0x93)
        self.assertEqual(parser.feed(b"\x01\x02" + valid), [valid])
        self.assertEqual(parser.take_unparsed(), b"\x01\x02")

        partial = bytes.fromhex("FE FE 68 12 34")
        self.assertEqual(parser.feed(partial), [])
        self.assertEqual(parser.take_unparsed(finalize=True), partial)

    def test_follow_up_frame_sequence_is_built_and_parsed(self):
        request = build_read_data("123456789012", "02010100", follow_up=True, sequence=3)
        parsed_request = parse_frame(request)
        self.assertEqual(parsed_request.frame_sequence, 3)
        self.assertEqual(parsed_request.payload, b"")
        response = build_frame("123456789012", 0xB2, encode_di("02010100") + b"\x05\x22\x03")
        parsed_response = parse_frame(response, self.registry)
        self.assertTrue(parsed_response.valid)
        self.assertTrue(parsed_response.follow_up)
        self.assertEqual(parsed_response.frame_sequence, 3)
        self.assertEqual(parsed_response.payload, b"\x05\x22")

    def test_config_can_be_copied_and_reloaded_without_development_example(self):
        with tempfile.TemporaryDirectory() as directory:
            target = Path(directory) / "identifiers.json"
            target.write_text(CONFIG_PATH.read_text(encoding="utf-8"), encoding="utf-8")
            registry = DataIdentifierRegistry.load(target)
            self.assertIsNone(registry.get("F0010001"))

    def test_identifier_categories_and_groups_follow_specification_order(self):
        self.assertEqual(
            list(self.registry.categories.items()),
            [("standard", "标准"), ("variable", "变量类"), ("parameter", "参数类"),
             ("event", "事件类"), ("other", "其他类")],
        )

        def groups(category):
            return list(dict.fromkeys(
                item.group_id for item in self.registry.definitions.values() if item.category == category
            ))

        self.assertEqual(groups("variable"), [
            "inverter_three_phase_voltage", "inverter_three_phase_current", "inverter_active_power",
            "inverter_reactive_power", "inverter_power_factor", "inverter_all_variables",
        ])
        self.assertEqual(groups("parameter"), [
            "inverter_rated_active_power", "inverter_rated_reactive_power", "inverter_output_type",
            "inverter_status", "inverter_active_power_adjustment", "inverter_reactive_power_adjustment",
            "inverter_power_factor_adjustment", "inverter_active_power_percentage_adjustment",
            "inverter_reactive_power_percentage_adjustment", "inverter_daily_energy",
            "active_power_schedule", "active_power_percent_schedule", "inverter_archive_count", "inverter_archive",
            "comm_err_limit", "voltage_over_limit_setting",  # 参数类最后两项，按标识号04E63001在前、04E63002在后排列
        ])
        self.assertEqual(groups("event"), [
            family + '_' + kind
            for family in ("event_switch", "event_active", "event_reactive", "event_factor",
                           "event_schedule", "event_voltage", "event_communication")
            for kind in ("count", "record")
        ])
        self.assertEqual(groups("standard"), [
            "standard", "converter_realtime", "converter_datetime", "converter_freeze", "converter_curve",
            "meter_parameter", "manufacturer_information",
        ])
        self.assertEqual(groups("other"), [
            "device_maintenance", "serial_port_parameter", "protocol_library_count", "protocol_library_slots",
        ])

        realtime_identifiers = [
            item.di for item in self.registry.definitions.values()
            if item.category == "standard" and item.group_id == "converter_realtime"
        ]
        self.assertEqual(realtime_identifiers, [
            "02010100", "0201FF00",
            "02020100", "0202FF00",
            "02030000", "02030100", "0203FF00",
            "02040000", "02040100", "0204FF00",
            "02050000", "02050100", "0205FF00",
            "02060000", "02060100", "0206FF00",
            "02800001",
        ])

    def test_interface_settings_round_trip_and_invalid_choice_fallback(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "settings.json"
            expected = {"mode": "直接收发", "device_port": "COM8", "parity": "偶"}
            save_settings(expected, path)
            self.assertEqual(load_settings(path), expected)
            self.assertEqual(saved_choice(load_settings(path), "parity", "无", ("无", "奇", "偶")), "偶")

            path.write_text("not json", encoding="utf-8")
            self.assertEqual(load_settings(path), {})
            self.assertEqual(saved_choice({"parity": "坏值"}, "parity", "无", ("无", "奇", "偶")), "无")

    def test_extended_identifier_ranges_and_shared_structures(self):
        rated_active = self.registry.get("04E60101")
        rated_reactive = self.registry.get("04E60201")
        self.assertEqual(rated_active.description, "逆变器1额定有功功率")
        self.assertEqual(rated_reactive.description, "逆变器1额定无功功率")
        self.assertEqual(self.registry.decode("04E60101", bytes.fromhex("34 12 00 00")),
                         [("额定有功功率", "0.1234", "kW")])
        self.assertEqual(self.registry.decode("04E60201", bytes.fromhex("78 56 00 00")),
                         [("额定无功功率", "0.5678", "kvar")])
        self.assertEqual(len(self.registry.get("04E601FF").read_response["fields"]), 12)
        self.assertEqual(len(self.registry.get("04E602FF").read_response["fields"]), 12)

        output_type = self.registry.get("04E60301")
        daily_energy = self.registry.get("04E60A01")
        archive_count = self.registry.get("04E62100")
        self.assertEqual(output_type.description, "逆变器1输出类型")
        self.assertEqual(archive_count.description, "光伏逆变器档案数")
        self.assertEqual(self.registry.decode("04E60301", b"\x00"), [("输出类型", "单相", "")])
        self.assertEqual(self.registry.decode("04E60301", b"\x01"), [("输出类型", "三相", "")])
        self.assertEqual(self.registry.decode("04E60A01", bytes.fromhex("78 56 34 12")),
                         [("日发电量", "123456.78", "kWh")])
        self.assertEqual(self.registry.decode("04E62100", bytes.fromhex("12")),
                         [("光伏逆变器档案数", "12", "")])
        self.assertEqual(archive_count.access, "read")
        self.assertEqual(archive_count.write_request, {})
        self.assertEqual(len(self.registry.get("04E603FF").read_response["fields"]), 12)
        self.assertEqual(len(self.registry.get("04E60AFF").read_response["fields"]), 12)

        voltage = self.registry.get("02E60101")
        self.assertEqual(voltage.description, "逆变器1三相电压块")
        self.assertEqual(voltage.access, "read")
        voltage_values = self.registry.decode("02E60101", bytes.fromhex("05 22 01 23 00 24"))
        self.assertEqual(voltage_values, [
            ("A相电压", "220.5", "V"), ("B相电压", "230.1", "V"), ("C相电压", "240", "V"),
        ])
        self.assertEqual(self.registry.get("02E601FF").description, "全部逆变器三相电压块")
        all_voltage = self.registry.get("02E601FF")
        self.assertEqual(sum(int(field["length"]) for field in all_voltage.read_response["fields"]), 72)
        all_voltage_payload = bytes.fromhex("05 22 01 23 00 24") + b"\xFF" * 66
        all_voltage_values = self.registry.decode("02E601FF", all_voltage_payload)
        self.assertEqual(all_voltage_values[0], ("逆变器1A相电压", "220.5", "V"))
        self.assertEqual(all_voltage_values[3], ("逆变器2A相电压", "--", "V"))
        self.assertEqual(len(all_voltage_values), 36)

        expected_variable_groups = {
            "02E60201": ("逆变器1三相电流块", 9),
            "02E60301": ("逆变器1瞬时有功功率块", 16),
            "02E60401": ("逆变器1瞬时无功功率块", 16),
            "02E60501": ("逆变器1功率因数块", 8),
            "02E60F01": ("逆变器1所有变量数据块", 55),
        }
        for di, (description, payload_length) in expected_variable_groups.items():
            definition = self.registry.get(di)
            self.assertEqual(definition.description, description)
            self.assertEqual(definition.access, "read")
            self.assertEqual(sum(int(field["length"]) for field in definition.read_response["fields"]), payload_length)

        signed_power = self.registry.decode("02E60301", bytes.fromhex(
            "34 12 00 80 00 00 00 00 00 00 00 00 00 00 00 00"
        ))
        self.assertEqual(signed_power[0], ("瞬时总有功功率", "-0.1234", "kW"))

        first = self.registry.get("04E60401")
        last = self.registry.get("04E6040C")
        all_devices = self.registry.get("04E604FF")
        self.assertEqual(first.description, "逆变器1运行状态")
        self.assertEqual(last.selector, "0C")
        self.assertEqual(all_devices.description, "全部逆变器运行状态")
        self.assertEqual(first.category, "parameter")
        self.assertEqual(first.access, "read_write")
        self.assertEqual(self.registry.encode("04E60401", {"status": "01"}), bytes.fromhex("01"))
        self.assertEqual(self.registry.decode("04E60401", b"\x00"), [("运行状态", "开机", "")])
        self.assertEqual(self.registry.decode("04E60401", b"\x01"), [("运行状态", "关机", "")])
        all_status = self.registry.decode("04E604FF", b"\x00\x01" + b"\xFF" * 10)
        self.assertEqual(len(all_status), 12)
        self.assertEqual(all_status[0], ("逆变器1运行状态", "开机", ""))
        self.assertEqual(all_status[1], ("逆变器2运行状态", "关机", ""))
        self.assertEqual(all_status[2], ("逆变器3运行状态", "--", ""))
        all_status_write = {
            f"inverter{index}_status": "开机" if index % 2 else "关机"
            for index in range(1, 13)
        }
        self.assertEqual(
            self.registry.encode("04E604FF", all_status_write),
            bytes.fromhex("00 01 00 01 00 01 00 01 00 01 00 01"),
        )

        archive = self.registry.encode("04E62101", {
            "address": "1", "brand": "TEST", "protocol_version": "0x0100", "port": "端口2（RJ45-II）",
        })
        self.assertEqual(len(archive), 36)
        self.assertEqual(archive[33:35], bytes.fromhex("00 01"))
        decoded = dict((name, value) for name, value, _unit in self.registry.decode("04E62101", archive))
        self.assertEqual(decoded["逆变器品牌"], "TEST")
        self.assertEqual(decoded["逆变器规约版本"], "0x0100")
        self.assertEqual(decoded["接入端口"], "端口2（RJ45-II）")
        wireless_archive = self.registry.encode("04E6210C", {
            "address": "247", "brand": "HUAWEI", "protocol_version": "0x0300", "port": "端口4（无线）",
        })
        self.assertEqual(wireless_archive[0], 247)
        self.assertEqual(wireless_archive[33:36], bytes.fromhex("00 03 04"))

    def test_inverter_archive_all_ff_delete_payload(self):
        delete_payload = self.registry.encode("04E62103", {"__all_ff__": True})  # 档案删除业务数据必须是完整36字节全FF。
        self.assertEqual(delete_payload, b"\xFF" * 36)

        frame = build_write_data("000102030405", "04E62103", delete_payload, preamble=4)
        parsed = parse_frame(frame, self.registry)
        self.assertTrue(parsed.valid)
        self.assertEqual(parsed.payload, delete_payload)  # 经过645减0x33解析后仍应恢复为36字节全FF业务数据。

        with self.assertRaises(ValueError):
            self.registry.encode("04000900", {"__all_ff__": True})  # 非档案数据标识不能借用整块全FF删除操作。

    def test_complex_datetime_and_type_descriptor_fields(self):
        datetime_field = {"name": "time", "description": "时间", "type": "bcd_datetime", "length": 5,
                          "format": "YYMMDDhhmm", "byte_order": "big"}
        encoded_time = encode_field("26-09-01 12:34", datetime_field)
        self.assertEqual(encoded_time, bytes.fromhex("26 09 01 12 34"))
        self.assertEqual(decode_field(encoded_time, datetime_field), "26-09-01 12:34")

        descriptor_field = {"name": "type", "description": "TTTT", "type": "type_descriptor",
                            "length": 2, "byte_order": "big"}
        descriptor = encode_field({"data_type": "int_16", "byte_order": "CDAB", "decimals": "2"}, descriptor_field)
        self.assertEqual(descriptor, bytes.fromhex("02 12"))
        self.assertIn("int_16 / CDAB / 2位小数", decode_field(descriptor, descriptor_field))

    def test_all_ff_field_is_displayed_as_invalid(self):
        bcd_field = {"name": "voltage", "description": "电压", "type": "bcd", "length": 2,
                     "byte_order": "little", "decimals": 1}
        ascii_field = {"name": "brand", "description": "品牌", "type": "ascii", "length": 4}
        self.assertEqual(decode_field(bytes.fromhex("FF FF"), bcd_field), "--")
        self.assertEqual(decode_field(bytes.fromhex("FF FF FF FF"), ascii_field), "--")

    def test_inverter_adjustments_support_single_and_independent_all_device_values(self):
        groups = {
            "04E605": ("active_power_adjustment", "-12.3456", bytes.fromhex("56 34 12 80"), 4),
            "04E606": ("reactive_power_adjustment", "-7.8901", bytes.fromhex("01 89 07 80"), 4),
            "04E607": ("power_factor_adjustment", "-0.975", bytes.fromhex("75 89"), 2),
            "04E608": ("active_power_percentage_adjustment", "100.0", bytes.fromhex("00 10"), 2),
            "04E609": ("reactive_power_percentage_adjustment", "-25.0", bytes.fromhex("50 82"), 2),
        }
        for prefix, (field_name, value, encoded, length) in groups.items():
            with self.subTest(prefix=prefix):
                single_di = prefix + "01"
                all_di = prefix + "FF"
                self.assertEqual(self.registry.get(single_di).access, "read_write")
                self.assertEqual(self.registry.encode(single_di, {field_name: value}), encoded)
                self.assertEqual(len(self.registry.get(all_di).read_response["fields"]), 12)
                self.assertEqual(len(self.registry.get(all_di).write_request["fields"]), 12)

                values = {
                    f"inverter{index}_{field_name}": value if index in (1, 12) else "FF"
                    for index in range(1, 13)
                }
                payload = self.registry.encode(all_di, values)
                self.assertEqual(len(payload), length * 12)
                self.assertEqual(payload[:length], encoded)
                self.assertEqual(payload[length:-length], b"\xFF" * (length * 10))
                self.assertEqual(payload[-length:], encoded)
                decoded = self.registry.decode(all_di, payload)
                self.assertNotEqual(decoded[0][1], "--")
                self.assertEqual(decoded[1][1], "--")
                self.assertNotEqual(decoded[-1][1], "--")

        active_percent_field = self.registry.get("04E60801").write_request["fields"][0]
        self.assertEqual(active_percent_field["write_hint"], "范围：0.0～110.0%，支持1位小数")
        with self.assertRaises(ValueError):
            self.registry.encode("04E60801", {"active_power_percentage_adjustment": "-0.1"})

    def test_percent_controls_allow_110_percent_boundaries(self):
        for prefix, field, limits in (
                ("04E608", "active_power_percentage_adjustment", ("0.0", "100.0", "110.0")),
                ("04E609", "reactive_power_percentage_adjustment", ("-110.0", "100.0", "110.0"))):
            for value in limits:
                with self.subTest(di=prefix, value=value):
                    payload = self.registry.encode(prefix + "01", {field: value})
                    self.assertEqual(len(payload), 2)
                    self.assertEqual(float(self.registry.decode(prefix + "01", payload)[0][1]), float(value))
                    all_fields = self.registry.get(prefix + "FF").write_request["fields"]
                    all_values = {item["name"]: "FF" for item in all_fields}
                    all_values[all_fields[0]["name"]] = value
                    combined = self.registry.encode(prefix + "FF", all_values)
                    self.assertEqual(combined[:2], payload)
                    self.assertEqual(combined[2:], bytes([0xFF]) * 22)
            for value in ("110.1", "-110.1"):
                with self.assertRaises(ValueError):
                    self.registry.encode(prefix + "01", {field: value})
        schedule = {"period1_start": "06:00", "period1_end": "07:00",
                    "period2_start": "18:00", "period2_end": "19:00",
                    "period1_percent": "110.0", "period2_percent": "FF"}
        payload = self.registry.encode("04E60C01", schedule)
        self.assertEqual(payload[8:], bytes.fromhex("00 11 FF FF"))
        for invalid in ("110.1", "-0.1"):
            with self.assertRaises(ValueError):
                self.registry.encode("04E60C01", dict(schedule, period1_percent=invalid))

    def test_immediate_controls_readback_ff_roundtrip(self):
        for prefix, size in (("04E604", 1), ("04E605", 4), ("04E606", 4), ("04E607", 2), ("04E608", 2), ("04E609", 2)):
            for suffix, count in (("01", 1), ("FF", 12)):
                di = prefix + suffix
                with self.subTest(di=di):
                    payload = bytes([255]) * (size * count)
                    cached = self.registry.decode_edit_values(di, payload)
                    self.assertEqual(len(cached), count)
                    self.assertEqual(set(cached.values()), {"FF"})
                    self.assertEqual(self.registry.encode(di, cached), payload)
                    mixed = bytes(size) + payload[size:]
                    cached = self.registry.decode_edit_values(di, mixed)
                    self.assertNotIn("--", cached.values())
                    self.assertEqual(self.registry.encode(di, cached), mixed)
                    for bad in (mixed[:-1], mixed + b"\xFF"):
                        with self.assertRaises(ValueError):
                            self.registry.decode_edit_values(di, bad)

    def test_switch_control_three_values(self):
        for value, raw in (("开机", b"\x00"), ("关机", b"\x01"), ("FF", b"\xFF")):
            self.assertEqual(self.registry.encode("04E60401", {"status": value}), raw)
        payload = bytes.fromhex("00 01 FF FF FF FF FF FF FF FF FF FF")
        cached = self.registry.decode_edit_values("04E604FF", payload)
        self.assertEqual(list(cached.values()), ["开机", "关机"] + ["FF"] * 10)
        self.assertEqual(self.registry.encode("04E604FF", cached), payload)
        with self.assertRaises(ValueError):
            self.registry.encode("04E60401", {"status": "02"})

    def test_time_control_all_readback_ff_roundtrip(self):
        for di, size in (("04E60BFF", 16), ("04E60CFF", 12)):
            with self.subTest(di=di):
                fields = self.registry.get(di).write_request["fields"]
                empty = bytes([0xFF]) * (size * 12)
                cached = self.registry.decode_edit_values(di, empty)
                self.assertEqual(len(cached), 72)
                self.assertEqual(set(cached.values()), {"FF"})
                self.assertEqual(self.registry.encode(di, cached), empty)
                partial = bytearray(empty)
                partial[:4] = bytes.fromhex("30 06 00 07")
                partial[8:10 if size == 12 else 12] = (bytes.fromhex("00 11") if size == 12 else bytes.fromhex("00 00 10 00"))
                cached = self.registry.decode_edit_values(di, bytes(partial))
                self.assertEqual(cached[fields[0]["name"]], "06:30")
                self.assertEqual(cached[fields[2]["name"]], "FF")
                self.assertEqual(self.registry.encode(di, cached), bytes(partial))
                for bad in (empty[:-1], empty + b"\xFF"):
                    with self.assertRaises(ValueError):
                        self.registry.decode_edit_values(di, bad)

    def test_active_power_time_controls_use_independent_hhmm_blocks(self):
        power_values = {
            "period1_start": "07:30", "period1_end": "08:45",
            "period2_start": "FF", "period2_end": "FF",
            "period1_power": "-12.3456", "period2_power": "56.7800",
        }
        power_payload = self.registry.encode("04E60B01", power_values)
        self.assertEqual(power_payload, bytes.fromhex("30 07 45 08 FF FF FF FF 56 34 12 80 00 78 56 00"))
        power_decoded = self.registry.decode("04E60B01", power_payload)
        self.assertEqual(power_decoded[0], ("第1次调节开始时间", "07:30", ""))
        self.assertEqual(power_decoded[2], ("第2次调节开始时间", "--", ""))
        self.assertEqual(power_decoded[4], ("第1次调节值", "-12.3456", "kW"))
        self.assertEqual(len(self.registry.get("04E60BFF").write_request["fields"]), 72)
        self.assertEqual(sum(int(field["length"]) for field in self.registry.get("04E60BFF").write_request["fields"]), 192)

        all_power_definition = self.registry.get("04E60BFF")
        all_power_values = {field["name"]: "FF" for field in all_power_definition.write_request["fields"]}
        for name, value in power_values.items():
            all_power_values[f"inverter1_{name}"] = value
        all_power_payload = self.registry.encode("04E60BFF", all_power_values)
        self.assertEqual(all_power_payload[:16], power_payload)
        self.assertEqual(all_power_payload[16:], b"\xFF" * 176)
        self.assertLessEqual(4 + 8 + len(all_power_payload), 255)

        percent_values = {
            "period1_start": "09:00", "period1_end": "10:00",
            "period2_start": "14:30", "period2_end": "15:45",
            "period1_percent": "100.0", "period2_percent": "25.0",
        }
        percent_payload = self.registry.encode("04E60C01", percent_values)
        self.assertEqual(percent_payload, bytes.fromhex("00 09 00 10 30 14 45 15 00 10 50 02"))
        percent_decoded = self.registry.decode("04E60C01", percent_payload)
        self.assertEqual(percent_decoded[0], ("第1次调节开始时间", "09:00", ""))
        self.assertEqual(percent_decoded[4], ("第1次调节值", "100", "%"))
        self.assertEqual(len(self.registry.get("04E60CFF").write_request["fields"]), 72)
        self.assertEqual(sum(int(field["length"]) for field in self.registry.get("04E60CFF").write_request["fields"]), 144)
        invalid_percent_values = dict(percent_values)
        invalid_percent_values["period1_percent"] = "-0.1"
        with self.assertRaises(ValueError):
            self.registry.encode("04E60C01", invalid_percent_values)

    def test_protocol_library_count_and_one_hundred_slots(self):
        count = self.registry.get("04E701FE")  # 协议库总数使用独立只读数据标识，不能被槽位组覆盖。
        self.assertIsNotNone(count)
        self.assertEqual(count.access, "read")
        self.assertEqual(self.registry.encode("04E701FE", {"protocol_count": 15}, "read_response"), b"\x0F")
        slots = [self.registry.get(f"04E701{index:02X}") for index in range(1, 101)]  # 01～64必须完整生成100个协议槽位。
        self.assertTrue(all(slot is not None and slot.access == "read_write" for slot in slots))
        self.assertEqual(sum(int(field["length"]) for field in slots[0].read_response["fields"]), 238)
        self.assertEqual(sum(int(field["length"]) for field in slots[-1].write_request["fields"]), 238)
        row_groups = {field["row_group"] for field in slots[0].read_response["fields"]}  # 134个属性应合并为33行寄存器块。
        self.assertEqual(len(row_groups), 33)
        self.assertEqual(sum(field["row_group"] == "feature" for field in slots[0].read_response["fields"]), 6)

    def test_protocol_library_wire_layout_and_invalid_slot_display(self):
        definition = self.registry.get("04E70101")  # 以首槽位验证238字节各结构段的拼接顺序。
        values = {}
        for field in definition.write_request["fields"]:  # 为全部134个详细字段生成可编码初值。
            if field["name"] == "manufacturer":
                values[field["name"]] = "TEST_MFR"
            elif field["type"] == "type_descriptor":
                values[field["name"]] = {"data_type": "uint_16", "byte_order": "ABCD", "decimals": "0"}
            else:
                values[field["name"]] = field.get("default", 0)
        payload = self.registry.encode(definition.di, values)
        self.assertEqual(len(payload), 238)
        self.assertEqual(payload[:8], b"TEST_MFR")
        self.assertEqual(payload[32:34], bytes.fromhex("00 01"))
        decoded = self.registry.decode(definition.di, payload)
        self.assertEqual(decoded[0][1], "TEST_MFR")
        invalid = self.registry.decode(definition.di, b"\xFF" * 238)  # 无效槽位的每个显示字段均应明确呈现为不可用。
        self.assertTrue(all(value == "--" for _, value, _ in invalid))
        cached = self.registry.decode_edit_values(definition.di, payload)  # 读到的详细字段必须能够无损回填并再次生成写报文。
        self.assertEqual(self.registry.encode(definition.di, cached), payload)
        self.assertEqual(self.registry.decode_edit_values(definition.di, b"\xFF" * 238), {})

        values["feature_lower"] = "1234"  # 特征上下限在写界面使用十进制文本，线上仍编码为4字节小端整数。
        values["feature_upper"] = "5678"
        limit_payload = self.registry.encode(definition.di, values)
        self.assertEqual(limit_payload[40:44], (1234).to_bytes(4, "little"))
        self.assertEqual(limit_payload[44:48], (5678).to_bytes(4, "little"))
        limit_cache = self.registry.decode_edit_values(definition.di, limit_payload)
        self.assertEqual(limit_cache["feature_lower"], "1234")
        self.assertEqual(limit_cache["feature_upper"], "5678")

        values["ua_address"] = "123"  # 协议库写界面的寄存器地址使用十进制，线上仍按uint16小端编码。
        address_payload = self.registry.encode(definition.di, values)
        self.assertEqual(address_payload[48:50], bytes.fromhex("7B 00"))
        address_cache = self.registry.decode_edit_values(definition.di, address_payload)
        self.assertEqual(address_cache["ua_address"], "123")


if __name__ == "__main__":
    unittest.main()
