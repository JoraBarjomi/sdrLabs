<div style="text-align: center; margin-top: 150px; margin-bottom: 250px;">
<div style="text-align: center; margin-top: 150px; margin-bottom: 250px;">
<div style="text-align: center; margin-top: 150px; margin-bottom: 250px;">
  <p style="font-size: 14px; text-transform: uppercase; letter-spacing: 2px;">Федеральное государственное образовательное бюджетное
учреждение высшего образования
«Сибирский государственный университет телекоммуникаций и
информатики» (ФГОБУ ВО «СибГУТИ»)</p>
  <h1 style="font-size: 36px; margin-top: 40px;">Отчет SDR №13 </h1>
  <p style="font-size: 18px; color: gray;">Согласованный фильтр -> синхронизация по Баркеру-13 -> декодирование QPSK </p>
</div>

<div style="text-align: right; margin-right: 50px;">
  <p><b>Выполнил:</b> Студент / Хоробров Георгий ИКС-433</p>
  <p><b>Проверил:</b> Преподаватель / Калачиков Александр Александрович</p>
</div>

<div style="text-align: center; margin-top: 150px;">
  <p>Новосибирск — 2026</p>
</div>

<div style="page-break-after: always;"></div></div></div>

---

### Выполнение работы:

#### 1. Согласованный фильтр на приемнике (RX)

Для подавления внеполосного шума и максимизации отношения сигнал/шум в точке взятия отсчета символа на приемной стороне был применен согласованный фильтр. Так как на передатчике используется прямоугольный формирующий фильтр длиной `kSps = 10` (вектор из 10 единиц), на приемнике используется та же функция свертки `convolve` с нормировкой на длину фильтра `norm = 10` (для предотвращения переполнения `int16_t`).

После согласованного фильтра прямоугольные импульсы преобразуются в треугольные с максимумом в центре символа.

Вызов согласованного фильтра в цикле приема (`main.cpp`):

```
std::vector<int16_t> h(kSps, 1);
...
convolve(rx_buffer.data(), static_cast<size_t>(sr), h.data(), h.size(),
         rx_filt.data(), static_cast<int32_t>(h.size()));
```

#### 2. Кадровая и частотная синхронизация (дифференциальный Баркер-13)

В начало каждого передаваемого пакета в `genBits` добавляется преамбула Баркера-13 (13 символов), после которой идут 13 байт полезной нагрузки (`"Hello, world!"`, 52 символа QPSK).

Из-за расхождения частот кварцевых генераторов (CFO) между передающим и приемным PlutoSDR созвездие непрерывно вращается, что разрушает обычную корреляцию. Поэтому в `utils/sync.h` была реализована **дифференциальная корреляция** (`find_barker`):

1. **Удаление DC:** вычисляется и вычитается среднее значение по каналам `I` и `Q` для подавления просачивания гетеродина на `0 МГц`.
2. **Поиск начала кадра:** коррелятор скользит по буферу с шагом `kSps` и сравнивает разности фаз соседних символов с эталоном разностей Баркера-13. Такой метод устойчив к вращению фазы (CFO) и дает четкий пик `peak_val` около `1.0` в точке старта пакета `peak_idx`.
3. **Оценка CFO и начальной фазы:** по углу накопленной дифференциальной суммы вычисляется скорость вращения фазы за один символ (`dphi_sym`), а затем по 13 символам преамбулы — стартовый угол поворота созвездия (`phase_rad`).

Фрагмент реализации `find_barker` (`utils/sync.h`):

```
// Разности соседних символов Баркера: b[m] * b[m+1]
static constexpr int kDiff[12] = {1, 1, 1, 1, -1, 1, -1, 1, -1, -1, -1, -1};

for (size_t i = 0; i + span < n_samples; i++) {
  double re = 0.0, im = 0.0, energy = 0.0;
  for (size_t m = 0; m < 12; m++) {
    const size_t i0 = 2 * (i + m * sps);
    const size_t i1 = 2 * (i + (m + 1) * sps);
    const double r0 = iq[i0] - res.dc_i, q0 = iq[i0 + 1] - res.dc_q;
    const double r1 = iq[i1] - res.dc_i, q1 = iq[i1 + 1] - res.dc_q;

    const double d = kDiff[m];
    re += d * (r1 * r0 + q1 * q0);
    im += d * (q1 * r0 - r1 * q0);
    energy += 0.5 * (r0 * r0 + q0 * q0 + r1 * r1 + q1 * q1);
  }
  if (energy < 1000.0) continue;
  const double corr = std::hypot(re, im) / (energy + 1e-9);
  if (corr > res.peak_val) {
    res.peak_val = corr;
    res.peak_idx = i;
    best_re = re;
    best_im = im;
  }
}
res.dphi_sym = std::atan2(best_im, best_re);
```

#### 3. Декодирование QPSK и удержание фазы (DD-PLL)

После нахождения пакета функция `decode_qpsk_ascii` отступает на 13 символов преамбулы и читает 52 символа сообщения. Для каждого символа выполняется:

- поворот точки на угол `-phi` для компенсации CFO и начальной фазы;
- жесткое решение по знакам `I` и `Q` (`< 0` -> `1`, `>= 0` -> `0`);
- подстройка фазы и остаточного сдвига частоты петлей **DD-PLL** (Decision-Directed Phase-Locked Loop) по отклонению принятой точки от ближайшего идеального угла созвездия $(\pm 1, \pm 1)$;
- сборка полученных бит по 8 штук в ASCII-символы.

Фрагмент декодера (`utils/sync.h`):

```
for (size_t k = 13; k < total_syms; k++) {
  const size_t idx = 2 * (sync.peak_idx + k * sps);
  const double si = iq[idx] - sync.dc_i;
  const double sq = iq[idx + 1] - sync.dc_q;

  const double cs = std::cos(-phi), sn = std::sin(-phi);
  const double ri = si * cs - sq * sn;
  const double rq = si * sn + sq * cs;

  bits.push_back(ri < 0.0 ? 1 : 0);
  bits.push_back(rq < 0.0 ? 1 : 0);

  // Подстройка фазы/CFO (DD-PLL)
  const double dec_i = (ri >= 0.0) ? 1.0 : -1.0;
  const double dec_q = (rq >= 0.0) ? 1.0 : -1.0;
  const double err =
      std::atan2(rq * dec_i - ri * dec_q, ri * dec_i + rq * dec_q);
  dphi += 0.03 * err;
  phi += dphi + 0.25 * err;
}
```

Вызов синхронизации и декодера в `main.cpp`:

```
auto sync = find_barker(rx_filt.data(), static_cast<size_t>(sr), kSps, 0.80);
if (sync.found) {
  const double cfo_hz =
      sync.dphi_sym * (sh.sample_rate / kSps) / (2.0 * M_PI);
  std::string msg = decode_qpsk_ascii(
      rx_filt.data(), static_cast<size_t>(sr), kSps, sync, 13);
  if (!msg.empty()) {
    printf("SYNC [idx=%zu, corr=%.2f, CFO=%.0f Hz]: \"%s\"\n",
           sync.peak_idx, sync.peak_val, cfo_hz, msg.c_str());
    sh.push_log("RX: " + msg);
  }
}
```

### Результат

![22.png](../images/22.png)

![23.png](../images/23.png)

![24.png](../images/24.png)
