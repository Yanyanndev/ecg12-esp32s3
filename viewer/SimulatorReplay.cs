using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text;
using System.Windows.Forms;

// Use the same byte stream decoder and lead calculation as the serial and BLE paths.
// This input has sample numbers only. Replay timing is reconstructed at 250 SPS.
partial class ECG12Viewer {
    const int FixtureRate = 250;
    const int FixtureLength = 1502;

    void LoadSimulator(string path) {
        timer.Stop();
        ResetSession();
        using (var file = new StreamReader(path, Encoding.UTF8, true)) {
            string header = file.ReadLine();
            if (header != "sample_index,CH1_raw,CH2_raw,CH3_raw,CH4_raw,CH5_raw,CH6_raw,CH7_raw,CH8_raw")
                throw new InvalidDataException("Expected the supplied eight-channel simulator CSV.");
            for (int n = 0; n < FixtureLength; n++) {
                string line = file.ReadLine();
                if (line == null) throw new EndOfStreamException("Missing simulator samples.");
                string[] fields = line.Split(',');
                if (fields.Length != 9 || fields[0] != n.ToString(CultureInfo.InvariantCulture))
                    throw new InvalidDataException("Nonconsecutive simulator sample number.");
                // 16 samples per timing interval, plus one shorter interval at the end.
                if (n % 16 == 0) FeedClockFrame(FixtureRate, (uint)n, (uint)(n * 4));
                var frame = new byte[28];
                frame[0] = 0xAB; frame[1] = 0xCD; frame[26] = 0xDC; frame[27] = 0xBA;
                for (int ch = 0; ch < 8; ch++) {
                    int v = int.Parse(fields[ch + 1], NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture);
                    if (v < -8388608 || v > 8388607) throw new InvalidDataException("Signed 24-bit value expected.");
                    for (int b = 0; b < 3; b++) frame[2 + ch * 3 + b] = (byte)(v >> (8 * b));
                }
                Feed(frame, frame.Length);
            }
            if (file.ReadLine() != null) throw new InvalidDataException("Unexpected trailing samples.");
        }
        FeedClockFrame(FixtureRate, FixtureLength, FixtureLength * 4);
        Drain();
        if (count != FixtureLength || history.Count != FixtureLength || latest == null ||
            !latest.Timed || latest.Rate != FixtureRate || clockGaps != 0 || badFooters != 0 || hostDrop != 0)
            throw new InvalidDataException("Replay failed the stream decoder checks.");
        window.SelectedIndex = 1;
        transport.Enabled = false;
        connect.Enabled = save.Enabled = false;
        foreach (Control group in Controls)
            if (group is FlowLayoutPanel)
                foreach (Control c in group.Controls)
                    if (c.Text == "刷新COM" || c.Text == "自动连接" || c.Text == "清屏" || c.Text == "保存心电图")
                        c.Enabled = false;
        Text = "ECG12  /  SKX-2000   ·   模拟器回放";
        log.Clear();
        Append("离线回放。可切换原始通道、导联、窗口与量程，双击展开单路。");
        status.Text = "SKX-2000 模拟器  |  1,502 帧  |  250 SPS 重建时基  |  未打开设备  |  不足 10 秒，不生成完整报告";
        UpdatePlot();
    }

    void VerifySimulator(string folder) {
        Directory.CreateDirectory(folder);
        Sample first = history.Peek();
        if (first.V[0] != -117451 || first.V[1] != 652807 || first.Leads[8] != 770258 ||
            latest.V[7] != 115517 || latest.Sequence != FixtureLength - 1 ||
            Math.Abs(latest.Time - 6.004) > 0.000001 ||
            chart.VisibleLeads != 12 || Math.Abs(chart.PlottedDuration - 6.004) > 0.0041)
            throw new InvalidDataException("The simulator fixture no longer matches.");
        Sample[] frames; double[] seconds;
        if (TryGetReport(out frames, out seconds))
            throw new InvalidDataException("A six-second recording must never produce a full ten-second report.");
        // Draw a standalone six-second preview. A live, docked chart is resized
        // by its parent and can exceed a fixed bitmap on high-DPI displays.
        Sample[] previewFrames = history.ToArray();
        Array.Resize(ref previewFrames, 6 * FixtureRate);
        using (var preview = new LeadPlot { Size = new Size(1440, 900), BackColor = Color.White, Font = Font })
        using (var image = new Bitmap(preview.Width, preview.Height)) {
            preview.SetSamples(Array.ConvertAll(previewFrames, s => s.Leads), 6, FixtureRate, 0,
                Array.ConvertAll(previewFrames, s => s.Time), true);
            preview.DrawToBitmap(image, new Rectangle(Point.Empty, image.Size));
            image.Save(Path.Combine(folder, "simulator-window.png"), System.Drawing.Imaging.ImageFormat.Png);
        }
        File.WriteAllText(Path.Combine(folder, "replay-test.txt"),
            "PASS: SKX-2000 1502 x 8 counts, 12 leads, 250 SPS reconstructed timing, short report rejected.\n");
    }
}
