<div style="text-align: center; margin-top: 150px; margin-bottom: 250px;">
  <p style="font-size: 14px; text-transform: uppercase; letter-spacing: 2px;">Федеральное государственное образовательное бюджетное
учреждение высшего образования
«Сибирский государственный университет телекоммуникаций и
информатики» (ФГОБУ ВО «СибГУТИ»)</p>
  <h1 style="font-size: 36px; margin-top: 40px;">Отчет SDR №15</h1>
  <p style="font-size: 18px; color: gray;">Передача. Приём. End-to-end.</p>
</div>

<div style="text-align: right; margin-right: 50px;">
  <p><b>Выполнил:</b> Студент / Хоробров Георгий ИКС-433</p>
  <p><b>Проверил:</b> Преподаватель / Калачиков Александр Александрович</p>
</div>

<div style="text-align: center; margin-top: 150px;">
  <p>Новосибирск — 2026</p>
</div>

<div style="page-break-after: always;"></div>

---

### Выполнение работы:

Последнее занятие было посвящено сквозной передаче и приёму. К этому моменту в программе уже был собран весь тракт: генерация бит, QPSK, upsampling, свёртка, передача, согласованный фильтр, поиск Баркера, компенсация фазы и декодирование. Проверили его на строке `Hello, world!`.

На передатчике `genBits` формирует 13 символов преамбулы Баркера (26 бит, каждый бит дублируется) и 13 байт строки (104 бита). Всего получается 130 бит, то есть 65 QPSK-символов:

```cpp
void genBits(std::vector<uint8_t>& bits) {
  for (uint8_t b : kBarkerBits) {
    bits.push_back(b);
    bits.push_back(b);
  }

  std::string s = "Hello, world!";
  for (char c : s) {
    std::bitset<8> bitsChar(static_cast<unsigned char>(c));
    for (int i = 7; i >= 0; i--) {
      bits.push_back(bitsChar[i]);
    }
  }
}
```

Далее идут модуляция и формирование сигнала:

```cpp
map_qpsk(bits, sym.data(), n_sym);
upsample(sym.data(), up.data(), n_sym, kSps);

std::vector<int16_t> h(kSps, 1);
convolve(up.data(), n_sym * kSps, h.data(), h.size(), convolved.data());
```

`kSps = 10`, поэтому после upsampling получается 650 комплексных отсчётов. В буфер TX сначала кладутся 12 служебных элементов, а за ними — `convolved`. Передача ставится на 4 мс вперёд:

```cpp
constexpr size_t header = 12;
if (2 * tx_mtu > header) {
  const size_t payload = std::min(convolved.size(), 2 * tx_mtu - header);
  std::copy(convolved.begin(), convolved.begin() + payload,
            tx_buff.begin() + header);
}
```

На приёмнике буфер проходит согласованный фильтр, затем ищется преамбула и декодируется полезная нагрузка:

```cpp
convolve(rx_buffer.data(), static_cast<size_t>(sr), h.data(), h.size(),
         rx_filt.data(), static_cast<int32_t>(h.size()));

auto sync = find_barker(rx_filt.data(), static_cast<size_t>(sr), kSps, 0.65);
if (sync.found) {
  const double cfo_hz =
      sync.dphi_sym * (sh.sample_rate / kSps) / (2.0 * M_PI);

  std::string msg = decode_qpsk_ascii(
      rx_filt.data(), static_cast<size_t>(sr), kSps, sync, 13);

  printf("SYNC [idx=%zu, corr=%.2f, CFO=%.0f Hz]: \"%s\"\n",
         sync.peak_idx, sync.peak_val, cfo_hz, msg.c_str());
  sh.push_log("RX: " + msg);
}
```

Запуск двух устройств в одном процессе:

```bash
./sdr both usb:1.6.5 usb:1.5.5
```

Частота дискретизации 2 МГц. Если преамбула найдена, в терминале и во вкладке `Лог` появляется строка:

```text
SYNC [idx=..., corr=..., CFO=...]: "Hello, world!"
```

В результате текст `Hello, world!` проходит весь тракт и принимается на втором PlutoSDR. Передача файла и изображения в текущей версии программы не реализована: в `genBits` жёстко задана строка из 13 байт, а `decode_qpsk_ascii` рассчитан на 13 байт полезной нагрузки. Проверена только передача текста.
