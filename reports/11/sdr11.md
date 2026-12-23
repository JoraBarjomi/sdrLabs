<div style="text-align: center; margin-top: 150px; margin-bottom: 250px;">
  <p style="font-size: 14px; text-transform: uppercase; letter-spacing: 2px;">Федеральное государственное образовательное бюджетное
учреждение высшего образования
«Сибирский государственный университет телекоммуникаций и
информатики» (ФГОБУ ВО «СибГУТИ»)</p>
  <h1 style="font-size: 36px; margin-top: 40px;">Отчет SDR №11</h1>
  <p style="font-size: 18px; color: gray;">Приёмник. Символьная синхронизация. ImGui-интерфейс.</p>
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

На этой неделе продолжили символьную синхронизацию и добавили в GUI инструменты, с которыми удобно смотреть сигнал после согласованного фильтра. В `main.cpp` буфер приёма сначала проходит свёртку, затем по нему ищется преамбула, а в GUI передаётся уже отфильтрованный буфер:

```cpp
convolve(rx_buffer.data(), static_cast<size_t>(sr), h.data(), h.size(),
         rx_filt.data(), static_cast<int32_t>(h.size()));

auto sync = find_barker(rx_filt.data(), static_cast<size_t>(sr), kSps, 0.65);

...
sh.rx.assign(rx_filt.begin(), rx_filt.begin() + 2 * sr);
sh.rx_seq.fetch_add(1, std::memory_order_relaxed);
```

Благодаря этому на графиках GUI видно сигнал после согласованного фильтра, а не сырой буфер. В интерфейсе появились:

- чекбокс `Децимация SPS` и слайдер `Offset`;
- созвездие I/Q и глазковые диаграммы для I и Q;
- автокорреляция и кросс-корреляция с TX-эталоном;
- пауза и пошаговый просмотр буфера;
- экспорт RX-буфера в `rx_snapshot.csv`;
- вкладка `Биты / ASCII`.

Выбор символьных отсчётов в GUI сделан так же, как в скрипте для созвездий. Если `decimate` включена, берётся каждый `sps`-й отсчёт, начиная с `offset`:

```cpp
const int max_off = static_cast<int>(sps) - 1;
offset = std::clamp(offset, 0, max_off);
const size_t step = decimate ? sps : 1;
const size_t start = decimate ? static_cast<size_t>(offset) : 0;

for (size_t k = start; k < n_rx; k += step) {
  frame_x.push_back(rx_i[k]);
  frame_y.push_back(rx_q[k]);
}
```

Управление в левой панели:

```cpp
ImGui::Checkbox("Децимация SPS", &decimate);
ImGui::SliderInt("Offset", &offset, 0, max_off);
```

Для глазковых диаграмм используется функция `plot_eye`. Она рисует до 40 трасс длины `2 * sps + 1` и сдвигает их с шагом `sps`:

```cpp
plot_eye("##p_eyei", rx_i, sps, static_cast<size_t>(offset), pal.ch1);
plot_eye("##p_eyeq", rx_q, sps, static_cast<size_t>(offset), pal.ch2);
```

По глазковой диаграмме видно, где отсчёт попадает в центр глаза. Если `offset` выбран правильно, дорожки сходятся в одной точке; если нет — они пересекаются в других местах.

Для поиска границы пакета добавили корреляцию с TX-эталоном. В GUI считается автокорреляция и кросс-корреляция `RX` с `TX`, а на графике отмечается максимум:

```cpp
compute_autocorr(rx_i, rx_q, autocorr, 128);
compute_xcorr_tx(rx_i, rx_q, wave_i, wave_q, xcorr_tx, xcorr_peak_idx,
                 xcorr_peak_val);
```

По автокорреляции видна периодичность сигнала, по кросс-корреляции — место пакета в буфере. Это помогает проверить работу `find_barker`.

В результате получился интерфейс, в котором можно менять `Offset`, включать и выключать децимацию, смотреть созвездие, глазковую диаграмму и корреляцию без пересборки программы. Это упростило дальнейшую отладку символьной синхронизации и декодера.
