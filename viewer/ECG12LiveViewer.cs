// 基于本地 MIT 许可 ECG8Viewer，适配 28 字节串口与 BLE 数据帧。见 NOTICE-MIT.txt。
// Windows自带.NET Framework + WinForms；独立exe，不负责烧录，不调用cmd。
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Diagnostics;
using System.Runtime.Versioning;
using System.Text;
using System.Windows.Forms;

[assembly: TargetFramework(".NETFramework,Version=v4.7")]

class Sample {
    public double[] V, Leads;
    public double Arrival, Time;
    public uint Sequence;
    public int Rate=250, Segment;
    public bool Timed;
}
partial class ECG12Viewer : Form {
    SerialPort port;
    Process bluetooth;
    bool bleReady;
    string bleAddress="";
    double lastFrameTime;
    bool rawView;
    readonly ComboBox transport=new ComboBox();
    internal const double MillivoltsPerCode = 2400.0 / (24 * 8388608);
    readonly ComboBox ports=new ComboBox(), window=new ComboBox(), amplitude=new ComboBox();
    static readonly double[] amplitudeLimits = {0, 25000, 50000, 100000, 250000, 500000, 1000000};
    readonly Button connect=new Button(), save=new Button();
    readonly Button overview=new Button();
    readonly Label status=new Label();
    readonly TextBox log=new TextBox();
    readonly LeadPlot chart = new LeadPlot();
    readonly Queue<Sample> history = new Queue<Sample>();
    const int LegacyRate = 250;
    Sample latest;
    double csvTime;
    long saturatedFrames;
    readonly System.Windows.Forms.Timer timer=new System.Windows.Forms.Timer();
    readonly Queue<Sample> samples=new Queue<Sample>();
    readonly Queue<string> messages=new Queue<string>();
    readonly object gate=new object();
    readonly List<byte> pending=new List<byte>();
    readonly List<Sample> clockBlock=new List<Sample>();
    bool hasClock;
    uint clockSequence, clockTick, originTick;
    int clockRate, clockSegment;
    long clockGaps;
    readonly Stopwatch clock=Stopwatch.StartNew();
    long count, hostDrop, badFooters;
    StreamWriter csv;
    FormWindowState overviewWindowState;

    public ECG12Viewer() {
        SuspendLayout();
        Text="LHE7909 十二导联实时心电图"; ClientSize=new Size(1480,900);
        MinimumSize=new Size(930,580);
        StartPosition=FormStartPosition.CenterScreen;
        Font=new Font("Microsoft YaHei UI",9); BackColor=Color.White;
        var top=new FlowLayoutPanel {Dock=DockStyle.Top,AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,Padding=new Padding(8),WrapContents=true};
        var title=new Label {Text="LHE7909 心电工作站   ·   台架 / 科研   ·   未经临床验证",AutoSize=true};
        top.Controls.Add(title);
        title.Font=new Font(Font.FontFamily,13,FontStyle.Bold);
        title.ForeColor=Color.FromArgb(26,53,75);
        top.SetFlowBreak(title,true);
        transport.Width=76; transport.DropDownStyle=ComboBoxStyle.DropDownList;
        transport.Items.AddRange(new object[]{"串口","蓝牙"}); transport.SelectedIndex=0;
        top.Controls.Add(transport);
        transport.SelectedIndexChanged+=(sender,e)=>ports.Enabled=transport.SelectedIndex==0;
        transport.EnabledChanged+=(sender,e)=>ports.Enabled=transport.Enabled && transport.SelectedIndex==0;

        ports.Width=95; ports.DropDownStyle=ComboBoxStyle.DropDownList; top.Controls.Add(ports);
        var refresh=new Button {Text="刷新COM",Width=80}; refresh.Click+=(s,e)=>RefreshPorts(); top.Controls.Add(refresh);
        transport.SelectedIndexChanged+=(sender,e)=>refresh.Enabled=transport.SelectedIndex==0;
        var automatic=new Button {Text="自动连接",Width=85};
        automatic.Click+=(sender,e)=>AutoConnect();
        top.Controls.Add(automatic);
        var view=new Button {Text="原始八通道",Width=102};
        view.Click+=(sender,e)=>{
            OpenLead(-1);
            rawView=!rawView;
            view.Text=rawView?"十二导联":"原始八通道";
            UpdatePlot();
        };
        top.Controls.Add(view);
        connect.Text="连接"; connect.Width=70; connect.Click+=(s,e)=>Toggle(); top.Controls.Add(connect);
        top.Controls.Add(new Label {Text="显示窗口",AutoSize=true,Margin=new Padding(10,8,0,0)});
        window.Width=70; window.DropDownStyle=ComboBoxStyle.DropDownList; window.Items.AddRange(new object[]{"5秒","10秒","2秒","1秒"}); window.SelectedIndex=0; window.SelectedIndexChanged+=(s,e)=>UpdatePlot(); top.Controls.Add(window);
        top.Controls.Add(new Label {Text="幅值 ±",AutoSize=true,Margin=new Padding(10,8,0,0)});
        amplitude.Width=100; amplitude.DropDownStyle=ComboBoxStyle.DropDownList;
        var options=new List<object>{"自动"};
        for(int n=1;n<amplitudeLimits.Length;++n) options.Add((amplitudeLimits[n]*MillivoltsPerCode).ToString("0.00")+" mV");
        amplitude.Items.AddRange(options.ToArray());
        amplitude.SelectedIndex=0; amplitude.SelectedIndexChanged+=(s,e)=>UpdatePlot(); top.Controls.Add(amplitude);
        var clear=new Button {Text="清屏",Width=70};
        clear.Click+=(s,e)=>ClearPlot(); top.Controls.Add(clear);
        save.Text="保存原始CSV"; save.Width=110; save.Click+=(s,e)=>ToggleSave(); top.Controls.Add(save);
        var export=new Button {Text="保存心电图",Width=104};
        export.Click+=(sender,e)=>ExportReport(); top.Controls.Add(export);
        overview.Text="返回总览"; overview.Width=96; overview.Visible=false;
        overview.Click+=(sender,e)=>OpenLead(-1); top.Controls.Add(overview);
        status.Dock=DockStyle.Bottom; status.Height=28;
        log.Dock=DockStyle.Bottom; log.Height=51; log.Multiline=true; log.ReadOnly=true; log.ScrollBars=ScrollBars.Vertical;
        chart.Dock=DockStyle.Fill;
        chart.BackColor=Color.FromArgb(244,246,249);
        chart.LeadActivated+=OpenLead;
        Controls.Add(chart); Controls.Add(log); Controls.Add(status); Controls.Add(top);
        AutoScaleDimensions=new SizeF(96,96);
        AutoScaleMode=AutoScaleMode.Dpi;
        transport.SelectedIndex=1;
        timer.Interval=100; timer.Tick+=(s,e)=>Drain(); timer.Start(); RefreshPorts();
        Append("板上模式需匹配串口 Serial 或蓝牙 BLE。幅值使用芯片标称参考和增益换算，尚未实测标定。");
        FormClosing+=(s,e)=>{ timer.Stop(); ClosePort(); CloseCsv(); };
        ResumeLayout(true);
    }
    protected override void OnShown(EventArgs e) {
        var workArea=Screen.FromControl(this).WorkingArea;
        if(Width>workArea.Width || Height>workArea.Height) {
            Width=Math.Min(Width,workArea.Width);
            Height=Math.Min(Height,workArea.Height);
            Location=new Point(workArea.Left+(workArea.Width-Width)/2,workArea.Top+(workArea.Height-Height)/2);
        }
        base.OnShown(e);
    }
    void OpenLead(int lead) {
        if(lead==chart.FocusedLead) return;
        if(lead>=0) {
            if(chart.FocusedLead<0) overviewWindowState=WindowState;
            chart.FocusedLead=lead;
            overview.Visible=true;
            WindowState=FormWindowState.Maximized;
        } else {
            chart.FocusedLead=-1;
            overview.Visible=false;
            WindowState=overviewWindowState;
        }
    }
    protected override bool ProcessCmdKey(ref Message msg,Keys keyData) {
        if(keyData==Keys.Escape && chart.FocusedLead>=0) {
            OpenLead(-1);
            return true;
        }
        return base.ProcessCmdKey(ref msg,keyData);
    }
    static double[] DecodeFrame(List<byte> bytes, int offset) {
        var values = new double[8];
        for (int ch = 0; ch < values.Length; ++ch) {
            int i = offset + 2 + ch * 3;
            int raw = bytes[i] | (bytes[i + 1] << 8) | (bytes[i + 2] << 16);
            values[ch] = (raw & 0x800000) == 0 ? raw : raw - 0x1000000;
        }
        return values;
    }
    void Feed(byte[] bytes, int length) {
        for (int i = 0; i < length; ++i) pending.Add(bytes[i]);
        int start = 0;
        while (pending.Count - start >= 2) {
            if (pending[start] != 0xAB || (pending[start + 1] != 0xCD && pending[start + 1] != 0xCE)) { ++start; continue; }
            if (pending.Count - start < 28) break;
            if (pending[start + 26] != 0xDC || pending[start + 27] != 0xBA) {
                ++badFooters;
                ++start;
                continue;
            }
            if(pending[start+1]==0xCE) {
                if(pending[start+2]=='E' && pending[start+3]=='C' && pending[start+4]=='G' && pending[start+5]=='1')
                    AcceptClock(pending[start+6] | pending[start+7]<<8, ReadUInt(start+8), ReadUInt(start+12));
            } else {
                var sample=new Sample { V=DecodeFrame(pending,start), Arrival=clock.Elapsed.TotalSeconds };
                if(!hasClock) Enqueue(sample);
                else if(clockBlock.Count<2048) clockBlock.Add(sample);
            }
            start += 28;
        }
        if (start > 0) pending.RemoveRange(0, start);
    }
    uint ReadUInt(int start) {
        return unchecked((uint)(pending[start] | pending[start+1]<<8 | pending[start+2]<<16 | pending[start+3]<<24));
    }
    void Enqueue(Sample sample) {
        if(samples.Count>=16000) { samples.Dequeue(); ++hostDrop; }
        samples.Enqueue(sample);
    }
    void AcceptClock(int rate, uint sequence, uint tick) {
        if(rate<250 || rate>8000 || rate%250!=0 || ((rate/250)&(rate/250-1))!=0) return;
        if(!hasClock) originTick=tick;
        else {
            uint elapsed=unchecked(tick-clockTick), distance=unchecked(sequence-clockSequence);
            double expected=distance*1000.0/clockRate;
            if(rate==clockRate && distance>0 && distance==clockBlock.Count
                && elapsed>0 && elapsed<=260 && Math.Abs(elapsed-expected)<=Math.Max(2,expected*.08)) {
                double first=unchecked(clockTick-originTick)/1000.0;
                for(int i=0;i<clockBlock.Count;++i) {
                    Sample sample=clockBlock[i];
                    sample.Time=first+elapsed*i/(1000.0*distance);
                    sample.Sequence=unchecked(clockSequence+(uint)i);
                    sample.Rate=clockRate;
                    sample.Timed=true;
                    sample.Segment=clockSegment;
                    Enqueue(sample);
                }
            } else {
                ++clockSegment;
                if(rate==clockRate) ++clockGaps;
                if(elapsed>60000) originTick=tick;
            }
        }
        hasClock=true;
        clockBlock.Clear();
        clockRate=rate; clockSequence=sequence; clockTick=tick;
    }
    void Receive(object sender, SerialDataReceivedEventArgs e) {
        var source = (SerialPort)sender;
        try {
            var bytes = new byte[4096];
            while (source.IsOpen && source.BytesToRead > 0) {
                int length = source.Read(bytes, 0, Math.Min(bytes.Length, source.BytesToRead));
                if (length == 0) break;
                lock (gate) {
                    if (!ReferenceEquals(source, port)) return;
                    Feed(bytes, length);
                }
            }
        } catch (Exception ex) {
            lock (gate) {
                if (ReferenceEquals(source, port) && messages.Count < 100)
                    messages.Enqueue("串口读取失败：" + ex.Message);
            }
        }
    }
    void RefreshPorts() {
        if(port!=null&&port.IsOpen)return;
        ports.Items.Clear(); var list=SerialPort.GetPortNames(); Array.Sort(list); ports.Items.AddRange(list);
        if(ports.Items.Count>0)ports.SelectedIndex=0;
    }
    void ResetSession() {
        CloseCsv();
        count=0; hostDrop=0; badFooters=0; clockGaps=0;
        history.Clear(); latest=null; csvTime=0; saturatedFrames=0;
        lastFrameTime=0; UpdatePlot();
    }
    void UseBle() {
        ResetSession();
        var source=new Process();
        string bridge=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"ble_bridge.py");
        string python=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,".venv","Scripts","python.exe");
        if (!File.Exists(python) || !File.Exists(bridge)) {
            Append("请先根据 viewer/README.md 为 BLE 建立独立的 Python 环境。");
            return;
        }
        source.StartInfo=new ProcessStartInfo(python,"-B -X utf8 \""+bridge+"\"") {
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,RedirectStandardInput=true,
            StandardOutputEncoding=Encoding.UTF8,StandardErrorEncoding=Encoding.UTF8
        };
        source.OutputDataReceived+=(sender,e)=>{
            lock(gate) {
                if(!ReferenceEquals(bluetooth,source) || e.Data==null) return;
                if(e.Data.StartsWith("DATA ")) {
                    byte[] bytes=Convert.FromBase64String(e.Data.Substring(5));
                    Feed(bytes,bytes.Length);
                } else if(e.Data.StartsWith("READY ")) {
                    bleReady=true; bleAddress=e.Data.Substring(6);
                    messages.Enqueue("蓝牙已订阅 "+e.Data.Substring(6)+"，等待数据。");
                } else messages.Enqueue(e.Data);
            }
        };
        source.ErrorDataReceived+=(sender,e)=>{
            lock(gate) if(ReferenceEquals(bluetooth,source)&&e.Data!=null && messages.Count<100)
                messages.Enqueue(e.Data);
        };
        bluetooth=source;
        try {
            source.Start();
            source.BeginOutputReadLine(); source.BeginErrorReadLine();
            connect.Text="断开"; transport.Enabled=false;
            Append("正在搜索 ESP32 EEG Device…");
        } catch(Exception ex) { Append("蓝牙启动失败："+ex.Message); ClosePort(); }
    }
    void AutoConnect() {
        if((port!=null && port.IsOpen)||bluetooth!=null) return;
        if(transport.SelectedIndex==0) RefreshPorts();
        Toggle();
    }
    void Toggle() {
        if((port!=null&&port.IsOpen)||bluetooth!=null){ClosePort();return;}
        if(transport.SelectedIndex==1){UseBle();return;}
        if(ports.SelectedItem==null){Append("没有可选COM：检查数据线、USB1、CH343驱动。");return;}
        try {
            port=new SerialPort(ports.SelectedItem.ToString(),3000000,Parity.None,8,StopBits.One){DtrEnable=false,RtsEnable=false,ReadTimeout=500,WriteTimeout=500,Encoding=Encoding.ASCII};
            ResetSession();
            port.DataReceived+=Receive; port.Open(); connect.Text="断开"; ports.Enabled=false; transport.Enabled=false;
            Append("串口已打开，等待板上数据帧。");
        } catch(Exception ex){Append("连接失败："+ex.Message);ClosePort();}
    }
    void ClosePort() {
        var old=port; port=null;
        if(old!=null)try{old.DataReceived-=Receive;if(old.IsOpen)old.Close();old.Dispose();}catch(Exception ex){Append("关闭串口："+ex.Message);}
        var process=bluetooth; bluetooth=null;
        if(process!=null) {
            try {
                if(!process.HasExited) {
                    process.StandardInput.WriteLine("STOP");
                    process.StandardInput.Flush();
                    if(!process.WaitForExit(1800)) process.Kill();
                }
            } catch(IOException) { if(!process.HasExited) process.Kill(); }
            catch(InvalidOperationException) {}
            finally { process.Dispose(); }
        }
        connect.Text="连接"; transport.Enabled=true; ports.Enabled=transport.SelectedIndex==0;
        lock(gate){
            pending.Clear(); samples.Clear(); clockBlock.Clear(); messages.Clear();
            hasClock=false; clockSegment=0; bleReady=false; bleAddress="";
        }
    }
    void Append(string s) { if(log.TextLength>12000)log.Text=log.Text.Substring(log.TextLength-8000);log.AppendText(s+Environment.NewLine); }
    void ToggleSave() {
        if(csv!=null){CloseCsv();return;}
        using(var dialog=new SaveFileDialog{Filter="CSV文件|*.csv",FileName="LHE7909_Raw_"+DateTime.Now.ToString("yyyyMMdd_HHmmss")+".csv"}) {
            if(dialog.ShowDialog()!=DialogResult.OK)return;
            try{csv=new StreamWriter(dialog.FileName,false,new UTF8Encoding(true));csv.WriteLine("received_index,nominal_s,host_arrival_s,CH1_raw,CH2_raw,CH3_raw,CH4_raw,CH5_raw,CH6_raw,CH7_raw,CH8_raw,device_s,configured_sps,segment");save.Text="停止保存";Append("正在保存真实收到的数据："+dialog.FileName);}
            catch(Exception ex){Append("保存失败："+ex.Message);CloseCsv();}
        }
    }
    void CloseCsv() {if(csv!=null){try{csv.Dispose();}catch(Exception){}csv=null;}save.Text="保存原始CSV";}
    static bool Clipped(double value) {
        return value == -8388608 || value == 8388607;
    }
    static readonly int[] chestSlots = {2,6,10,3,7,11};
    internal static double[] DeriveLeads(double[] raw) {
        double i = Clipped(raw[0]) ? double.NaN : raw[0];
        double ii = Clipped(raw[1]) ? double.NaN : raw[1];
        double offset = (i + ii) / 3.0;
        var leads = new double[12];
        leads[0]=i; leads[1]=-(i+ii)/2; leads[4]=ii; leads[5]=i-ii/2;
        leads[8]=ii-i; leads[9]=ii-i/2;
        for (int ch=0;ch<6;++ch)
            leads[chestSlots[ch]]=Clipped(raw[ch+2]) ? double.NaN : raw[ch+2]-offset;
        return leads;
    }
    void UpdatePlot() {
        int seconds = window.SelectedIndex == 1 ? 10 : window.SelectedIndex == 2 ? 2 : window.SelectedIndex == 3 ? 1 : 5;
        double fixedLimit = amplitudeLimits[Math.Max(0,amplitude.SelectedIndex)];
        chart.RawView=rawView;
        var frames=history.ToArray();
        chart.SetSamples(Array.ConvertAll(frames,sample=>rawView?sample.V:sample.Leads),
            seconds,latest==null?LegacyRate:latest.Rate,fixedLimit,
            Array.ConvertAll(frames,sample=>sample.Time),latest!=null && latest.Timed);
    }
    void ClearPlot() {
        // Drain pending samples so the recording stays continuous across a display reset.
        Drain();
        history.Clear();
        UpdatePlot();
    }
    void Drain() {
        var batch=new List<Sample>(); var lines=new List<string>();
        long dropped, invalid, timingLoss; bool subscribed; string address;
        lock(gate) {
            while(samples.Count>0&&batch.Count<3000) batch.Add(samples.Dequeue());
            while(messages.Count>0) lines.Add(messages.Dequeue());
            dropped=hostDrop; invalid=badFooters; timingLoss=clockGaps; subscribed=bleReady; address=bleAddress;
        }
        foreach(string l in lines) Append(l);
        if(bluetooth!=null && bluetooth.HasExited) {
            Append("蓝牙连接已结束。");
            ClosePort();
            subscribed=false;
        }
        foreach(var sample in batch) {
            if(!sample.Timed) sample.Time=count/(double)LegacyRate;
            if(latest!=null && (latest.Timed!=sample.Timed || latest.Rate!=sample.Rate
                || latest.Segment!=sample.Segment
                || (sample.Timed && sample.Sequence!=unchecked(latest.Sequence+1)))) history.Clear();
            sample.Leads=DeriveLeads(sample.V);
            if(Array.Exists(sample.V, Clipped)) ++saturatedFrames;
            history.Enqueue(sample);
            latest=sample;
            lastFrameTime=sample.Arrival;
            while(history.Peek().Time<sample.Time-10.25) history.Dequeue();
            if(csv!=null) try {
                csv.Write(count.ToString(CultureInfo.InvariantCulture)+","+csvTime.ToString("F6",CultureInfo.InvariantCulture)+","+sample.Arrival.ToString("F6",CultureInfo.InvariantCulture));
                foreach(double v in sample.V) csv.Write(","+v.ToString("F1",CultureInfo.InvariantCulture));
                csv.Write(sample.Timed ? ","+sample.Time.ToString("F6",CultureInfo.InvariantCulture)+","
                    +sample.Rate.ToString(CultureInfo.InvariantCulture)+","+sample.Segment.ToString(CultureInfo.InvariantCulture) : ",,,");
                csv.WriteLine();
            } catch(Exception ex){Append("CSV写入失败："+ex.Message);CloseCsv();}
            ++count;
            csvTime+=1.0/sample.Rate;
        }
        if(batch.Count>0) {
            UpdatePlot();
            if(csv!=null) csv.Flush();
        }
        status.Text="收到 "+count+" 帧 | 帧尾错误 "+invalid+" | PC队列丢帧 "+dropped+" | 时基断段 "+timingLoss
            +" | 饱和帧 "+saturatedFrames+" | "+(bluetooth!=null?(subscribed?"BLE "+address:"正在搜索 ESP32 EEG Device"):(port!=null&&port.IsOpen?port.PortName+" · 3 Mbps":"未连接"))
            +(count==0?"":clock.Elapsed.TotalSeconds-lastFrameTime>1.5?" | 暂无新数据":" | 持续接收");
    }
    bool TryGetReport(out Sample[] frames, out double[] seconds) {
        seconds=null;
        frames=null;
        if(latest==null || history.Count==0 || clock.Elapsed.TotalSeconds-lastFrameTime>1.5) return false;
        var retained=history.ToArray();
        if(latest.Timed) {
            lock(gate) if(clockRate!=latest.Rate || clockSegment!=latest.Segment) return false;
            double start=latest.Time+1.0/latest.Rate-10;
            if(history.Peek().Time>start+0.000001) return false;
            frames=Array.FindAll(retained,s=>s.Time>=start-0.000001);
            if(Math.Abs(frames.Length-latest.Rate*10)>latest.Rate*.2) return false;
            seconds=Array.ConvertAll(frames,s=>Math.Max(0,s.Time-start));
        } else {
            if(retained.Length<10*LegacyRate) return false;
            frames=new Sample[10*LegacyRate];
            Array.Copy(retained,retained.Length-frames.Length,frames,0,frames.Length);
            if(Math.Abs(latest.Arrival-frames[0].Arrival-10)>0.5) return false;
            for(int i=1;i<frames.Length;++i)
                if(frames[i].Arrival-frames[i-1].Arrival>.5) return false;
        }
        return !Array.Exists(frames,sample=>Array.Exists(sample.V,Clipped));
    }
    void ExportReport() {
        Drain();
        Sample[] frames;
        double[] seconds;
        if(!TryGetReport(out frames,out seconds)) {
            MessageBox.Show("需要同一采样率下连续约 10 秒的数据，且各导联无满量程饱和。","暂不能出图");
            return;
        }
        try {
            string folder=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),"ECG 台架图");
            Directory.CreateDirectory(folder);
            string path=Path.Combine(folder,"ECG12_"+DateTime.Now.ToString("yyyyMMdd_HHmmss_fff")+".png");
            EcgSheet.Save(path,Array.ConvertAll(frames,sample=>sample.Leads),DateTime.Now,latest.Rate,seconds);
            Append("已保存 "+path);
            Process.Start(path);
        } catch(Exception ex) { Append("图像保存或打开失败："+ex.Message); }
    }
    void OpenPort(string device) {
        transport.SelectedIndex=0;
        ports.SelectedItem = device;
        if (ports.SelectedItem == null) throw new IOException("找不到 " + device);
        Toggle();
        if (port == null || !port.IsOpen) throw new IOException("无法打开 " + device);
    }
    void VerifyParser(string directory) {
        var frame = new byte[28];
        frame[0] = 0xAB; frame[1] = 0xCD;
        frame[26] = 0xDC; frame[27] = 0xBA;
        int[] expected = { 0, 1, -1, -8388608, 8388607, -242, 333, 98765 };
        for (int i = 0; i < expected.Length; ++i) {
            int offset = 2 + 3 * i;
            for (int b = 0; b < 3; ++b) frame[offset + b] = (byte)(expected[i] >> (8 * b));
        }
        Feed(new byte[] { 0x08, 0x20, 0xAB }, 3);
        var damaged = (byte[])frame.Clone();
        damaged[27] = 0;
        Feed(damaged, damaged.Length);
        foreach (byte value in frame) Feed(new byte[] { value }, 1);
        if (samples.Count != 1 || badFooters != 1) throw new Exception("Frame sync");
        var actual = samples.Peek().V;
        for (int i = 0; i < expected.Length; ++i)
            if (actual[i] != expected[i]) throw new Exception("Signed ADC decode");
        var values = DeriveLeads(new double[]{3,6,10,11,12,13,14,15});
        var reference = new double[]{3,-4.5,7,10,6,0,8,11,3,4.5,9,12};
        for (int i=0;i<reference.Length;++i)
            if (values[i]!=reference[i]) throw new Exception("Lead derivation");
        if (!double.IsNaN(DeriveLeads(new double[]{8388607,6,10,11,12,13,14,15})[2]))
            throw new Exception("Dependent lead must be masked");
        Drain();
        amplitude.SelectedIndex=3;
        if (chart.ScaleLimit!=100000) throw new Exception("Fixed amplitude scale");
        var first = new double[12]; first[0]=4;
        var second = new double[12]; second[0]=8;
        var third = new double[12]; third[0]=1;
        chart.SetSamples(new[]{first,second,third},5,LegacyRate,0);
        if(chart.PeakToPeak(0)!=7) throw new Exception("Peak-to-peak amplitude");
        ClearPlot();
        if (history.Count!=0 || count!=1 || chart.VisibleLeads!=0)
            throw new Exception("Clear must keep the acquisition count");
        var testReport = new double[2500][];
        for(int n=0;n<testReport.Length;++n) {
            var raw = new double[8];
            for(int i=0;i<raw.Length;++i) raw[i]=(i+1)*4000*Math.Sin(n*2*Math.PI/250);
            testReport[n]=DeriveLeads(raw);
        }
        EcgSheet.Save(Path.Combine(directory,"synthetic_report.png"),testReport,DateTime.Now);
        foreach(int rate in new[]{250,500,1000,2000,4000,8000}) VerifyTimebase(rate,directory);
        File.WriteAllText(Path.Combine(directory, "parser-test.txt"),
            "PASS: legacy decoder and leads, timestamp wrap, 1/5-second rolling windows, "
            +"10-second report at 250/500/1000/2000/4000/8000 SPS, rate changes and missing samples.");
    }
    void FeedClockFrame(int rate,uint sequence,uint tick) {
        var frame=new byte[28];
        frame[0]=0xAB; frame[1]=0xCE;
        frame[2]=(byte)'E'; frame[3]=(byte)'C'; frame[4]=(byte)'G'; frame[5]=(byte)'1';
        frame[6]=(byte)rate; frame[7]=(byte)(rate>>8);
        for(int i=0;i<4;++i) {
            frame[8+i]=(byte)(sequence>>(8*i));
            frame[12+i]=(byte)(tick>>(8*i));
        }
        frame[26]=0xDC; frame[27]=0xBA;
        Feed(new[]{frame[0]},1);
        var rest=new byte[27];
        Array.Copy(frame,1,rest,0,27);
        Feed(rest,27);
    }
    void VerifyTimebase(int rate,string directory) {
        ClosePort();
        ResetSession();
        var sampleFrame=new byte[28];
        sampleFrame[0]=0xAB; sampleFrame[1]=0xCD;
        sampleFrame[26]=0xDC; sampleFrame[27]=0xBA;
        uint tick=uint.MaxValue-40, sequence=uint.MaxValue-21;
        int blockSize=rate*64/1000;
        FeedClockFrame(rate,sequence,tick);
        for(int block=0;block<163;++block) {
            for(int i=0;i<blockSize;++i) Feed(sampleFrame,28);
            tick=unchecked(tick+64); sequence=unchecked(sequence+(uint)blockSize);
            FeedClockFrame(rate,sequence,tick);
            if(block%4==3) Drain();
        }
        Drain();
        if(latest==null || !latest.Timed || latest.Rate!=rate || count!=163L*blockSize || clockGaps!=0)
            throw new Exception("Timed acquisition "+rate);
        window.SelectedIndex=0; UpdatePlot();
        if(Math.Abs(chart.PlottedDuration-5)>1.0/rate+.000001) throw new Exception("5-second live window "+rate);
        window.SelectedIndex=3; UpdatePlot();
        if(Math.Abs(chart.PlottedDuration-1)>1.0/rate+.000001) throw new Exception("1-second live window "+rate);
        Sample[] frames;
        double[] relative;
        if(!TryGetReport(out frames,out relative) || frames.Length!=10*rate ||
            Math.Abs(relative[relative.Length-1]-(10-1.0/rate))>.000001)
            throw new Exception("10-second report window "+rate);
        if(rate==500) {
            EcgSheet.Save(Path.Combine(directory,"timed_500_report.png"),Array.ConvertAll(frames,s=>s.Leads),DateTime.Now,rate,relative);
            using(var preview=new LeadPlot { Size=new Size(1330,730), BackColor=Color.White, Font=Font })
            using(var image=new Bitmap(preview.Width,preview.Height)) {
                preview.SetSamples(Array.ConvertAll(frames,s=>s.Leads),5,rate,0,relative,true);
                preview.DrawToBitmap(image,new Rectangle(0,0,image.Width,image.Height));
                image.Save(Path.Combine(directory,"timed_live.png"),System.Drawing.Imaging.ImageFormat.Png);
            }
        }

        for(int i=1;i<blockSize;++i) Feed(sampleFrame,28);
        tick=unchecked(tick+64); sequence=unchecked(sequence+(uint)blockSize);
        FeedClockFrame(rate,sequence,tick);
        Drain();
        if(clockGaps!=1 || TryGetReport(out frames,out relative)) throw new Exception("Lost frame crossing");
        int newRate=rate==250?500:250, newBlockSize=newRate*64/1000;
        FeedClockFrame(newRate,sequence,tick);
        for(int i=0;i<newBlockSize;++i) Feed(sampleFrame,28);
        FeedClockFrame(newRate,unchecked(sequence+(uint)newBlockSize),unchecked(tick+64));
        Drain();
        if(latest.Rate!=newRate || history.Count!=newBlockSize || TryGetReport(out frames,out relative))
            throw new Exception("Mixed sample rates");
    }
    void VerifyLive(string device, string directory) {
        Show();
        if(device=="BLE") { transport.SelectedIndex=1; UseBle(); } else OpenPort(device);
        var watch = Stopwatch.StartNew();
        while (watch.Elapsed.TotalSeconds < (device=="BLE"?23:12)) {
            Application.DoEvents();
            System.Threading.Thread.Sleep(20);
        }
        Drain();
        var result = "frames="+count+" plotted_leads="+chart.VisibleLeads+" bad_footers="+badFooters
            +" host_drops="+hostDrop+" saturated_frames="+saturatedFrames+" timing_gaps="+clockGaps
            +" device_clock="+(latest!=null && latest.Timed)+" sample_rate="+(latest==null?0:latest.Rate)
            +" plotted_seconds="+chart.PlottedDuration.ToString("F3",CultureInfo.InvariantCulture);
        if(count>1) {
            using(var image=new Bitmap(Width,Height)) {
                DrawToBitmap(image,new Rectangle(0,0,Width,Height));
                image.Save(Path.Combine(directory,"live.png"),System.Drawing.Imaging.ImageFormat.Png);
            }
        }
        int leads=chart.VisibleLeads;
        rawView=true; UpdatePlot();
        result+=" raw_channels="+chart.VisibleLeads;
        Sample[] frames;
        double[] seconds;
        if(TryGetReport(out frames,out seconds)) {
            EcgSheet.Save(Path.Combine(directory,"report.png"),Array.ConvertAll(frames,sample=>sample.Leads),DateTime.Now,latest.Rate,seconds);
            result+=" report=ok";
        }
        ClosePort();
        File.WriteAllText(Path.Combine(directory,"verify.txt"),result,Encoding.UTF8);
        if(count<2||leads!=12||chart.VisibleLeads!=8) Environment.ExitCode=1;
    }
    [STAThread] static void Main(string[] args) {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        if (args.Length == 2 && args[0] == "--parser-test") {
            using (var app = new ECG12Viewer()) app.VerifyParser(args[1]);
            return;
        }
        if (args.Length == 3 && args[0] == "--check") {
            using (var app = new ECG12Viewer()) app.VerifyLive(args[1], args[2]);
            return;
        }
        if ((args.Length == 2 && args[0] == "--replay") || (args.Length == 3 && args[0] == "--replay-test")) {
            using (var replay = new ECG12Viewer()) {
                try {
                    replay.LoadSimulator(args[1]);
                    if (args[0] == "--replay-test") replay.VerifySimulator(args[2]);
                    else Application.Run(replay);
                } catch (Exception ex) {
                    if (args[0] == "--replay") MessageBox.Show(ex.Message,"回放文件错误");
                    Environment.ExitCode=1;
                }
            }
            return;
        }
        var viewer = new ECG12Viewer();
        if (args.Length == 2 && args[0] == "--port") {
            viewer.Shown += (sender, e) => {
                try { if(args[1]=="BLE"){viewer.transport.SelectedIndex=1; viewer.UseBle();} else viewer.OpenPort(args[1]); }
                catch(Exception ex) { viewer.Append(ex.Message); }
            };
        }
        Application.Run(viewer);
    }
}


sealed class LeadPlot : Panel {
    static readonly string[] Labels = {"I","aVR","V1","V4","II","aVL","V2","V5","III","aVF","V3","V6"};
    static readonly Color Ink=Color.FromArgb(23,43,61);
    static readonly Color Muted=Color.FromArgb(74,91,108);
    static readonly Color TraceColor=Color.FromArgb(22,61,77);
    double[][] plotted = new double[0][];
    double[] elapsed = new double[0];
    readonly double[] center = new double[12];
    readonly double[] peakToPeak = new double[12];
    readonly double[] leadPeak = new double[12];
    double limit = 25000;
    double fixedScale;
    int windowSeconds = 5;
    int sampleRate=250;
    int focusedLead=-1;
    float pixelScale=1;
    bool deviceTimed;
    Point? pointer;
    public bool RawView { get; set; }
    public int VisibleLeads { get; private set; }
    public double ScaleLimit { get { return limit; } }
    internal double PlottedDuration { get { return elapsed.Length<2?0:elapsed[elapsed.Length-1]-elapsed[0]; } }
    internal double PeakToPeak(int lead) { return peakToPeak[lead]; }
    internal event Action<int> LeadActivated;

    internal int FocusedLead {
        get { return focusedLead; }
        set {
            focusedLead=value;
            pointer=null;
            Cursor=Cursors.Default;
            AccessibleName=value<0?"心电波形总览":LeadName(value)+" 波形详情";
            Invalidate();
        }
    }

    public LeadPlot() {
        DoubleBuffered=true;
        ResizeRedraw=true;
        SetStyle(ControlStyles.StandardDoubleClick,true);
        AccessibleName="心电波形总览";
        AccessibleDescription="双击任一导联查看时间和电压";
    }

    public void SetSamples(double[][] samples,int seconds,int rate,double fixedLimit,double[] times=null,bool timed=false) {
        windowSeconds=seconds;
        sampleRate=rate;
        deviceTimed=timed;
        fixedScale=fixedLimit;
        int start=Math.Max(0,samples.Length-seconds*rate);
        double end=times!=null && times.Length>0?times[times.Length-1]:(samples.Length-1)/(double)rate;
        double origin=end-seconds;
        if(times!=null) {
            start=0;
            while(start<times.Length && times[start]<origin) ++start;
        }
        int length=samples.Length-start;
        plotted=new double[length][];
        elapsed=new double[length];
        Array.Copy(samples,start,plotted,0,length);
        for(int i=0;i<length;++i)
            elapsed[i]=(times==null?(start+i)/(double)rate:times[start+i])-origin;
        double peak=0;
        VisibleLeads=0;
        for(int ch=0;ch<(RawView?8:12);++ch) {
            var clean=new List<double>();
            int stride=Math.Max(1,length/768);
            double minimum=double.PositiveInfinity, maximum=double.NegativeInfinity;
            int valid=0;
            for(int i=0;i<length;++i) {
                double value=plotted[i][ch];
                if(double.IsNaN(value)) continue;
                minimum=Math.Min(minimum,value);
                maximum=Math.Max(maximum,value);
                if(valid%stride==0) clean.Add(value);
                ++valid;
            }
            center[ch]=0;
            leadPeak[ch]=0;
            peakToPeak[ch]=double.NaN;
            if(clean.Count==0) continue;
            clean.Sort();
            if(valid>1) {
                ++VisibleLeads;
                peakToPeak[ch]=maximum-minimum;
            }
            center[ch]=(clean[(clean.Count-1)/2]+clean[clean.Count/2])/2;
            leadPeak[ch]=Math.Max(Math.Abs(minimum-center[ch]),Math.Abs(maximum-center[ch]));
            peak=Math.Max(peak,leadPeak[ch]);
        }
        limit=fixedLimit>0 ? fixedLimit : Math.Max(25000,Math.Ceiling(peak/25000)*25000);
        Invalidate();
    }

    string LeadName(int lead) { return RawView?"CH"+(lead+1):Labels[lead]; }

    RectangleF OverviewCard(int lead) {
        float gap=10*pixelScale, footer=32*pixelScale;
        int rows=RawView?2:3;
        float width=(ClientSize.Width-5*gap)/4;
        float height=(ClientSize.Height-footer-(rows+1)*gap)/rows;
        return new RectangleF(gap+(lead%4)*(width+gap),gap+(lead/4)*(height+gap),width,height);
    }

    RectangleF DetailPlot() {
        return RectangleF.FromLTRB(100*pixelScale,104*pixelScale,
            ClientSize.Width-32*pixelScale,ClientSize.Height-78*pixelScale);
    }

    protected override void OnMouseDoubleClick(MouseEventArgs e) {
        base.OnMouseDoubleClick(e);
        if(e.Button!=MouseButtons.Left || LeadActivated==null) return;
        if(FocusedLead>=0) {
            LeadActivated(-1);
            return;
        }
        for(int lead=0;lead<(RawView?8:12);++lead) {
            if(!OverviewCard(lead).Contains(e.X,e.Y)) continue;
            LeadActivated(lead);
            return;
        }
    }

    protected override void OnMouseMove(MouseEventArgs e) {
        base.OnMouseMove(e);
        RectangleF bounds=DetailPlot();
        if(FocusedLead>=0 && bounds.Contains(e.X,e.Y)) {
            pointer=e.Location;
            Cursor=Cursors.Cross;
            Invalidate();
        } else ClearPointer();
    }

    protected override void OnMouseLeave(EventArgs e) {
        base.OnMouseLeave(e);
        ClearPointer();
    }

    void ClearPointer() {
        Cursor=Cursors.Default;
        if(!pointer.HasValue) return;
        pointer=null;
        Invalidate();
    }

    protected override void OnPaint(PaintEventArgs e) {
        base.OnPaint(e);
        var g=e.Graphics;
        pixelScale=DeviceDpi/96f;
        g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.ClearTypeGridFit;
        if(FocusedLead>=0) {
            DrawDetail(g);
            return;
        }
        float s=pixelScale;
        using(var label=new Font(Font.FontFamily,13,FontStyle.Bold))
        using(var tick=new Font(Font.FontFamily,9))
        using(var text=new SolidBrush(Ink))
        using(var grid=new Pen(Color.FromArgb(226,226,226)))
        using(var major=new Pen(Color.FromArgb(187,187,187)))
        using(var edge=new Pen(Color.FromArgb(221,229,236)))
        using(var trace=new Pen(TraceColor,1.4f*s)) {
            for(int ch=0;ch<(RawView?8:12);++ch) {
                RectangleF card=OverviewCard(ch);
                if(card.Width<65*s || card.Height<64*s) return;
                g.FillRectangle(Brushes.White,card);
                g.DrawRectangle(edge,card.X,card.Y,card.Width,card.Height);
                g.DrawString(LeadName(ch),label,text,card.Left+9*s,card.Top+3*s);
                var amplitudeLabel=RawView && plotted.Length>0 ? "ADC "+plotted[plotted.Length-1][ch].ToString("N0") :
                    "峰峰值 "+PeakLabel(ch);
                float amplitudeWidth=g.MeasureString(amplitudeLabel,tick).Width;
                g.DrawString(amplitudeLabel,tick,text,card.Right-9*s-amplitudeWidth,card.Top+8*s);
                var area=RectangleF.FromLTRB(card.Left+12*s,card.Top+30*s,card.Right-13*s,card.Bottom-20*s);
                for(int i=0;i<=windowSeconds*5;++i) {
                    float x=area.Left+area.Width*i/(windowSeconds*5);
                    g.DrawLine(i%5==0?major:grid,x,area.Top,x,area.Bottom);
                }
                for(int i=0;i<=8;++i) {
                    float y=area.Top+area.Height*i/8;
                    g.DrawLine(i==4?major:grid,area.Left,y,area.Right,y);
                }
                for(int sec=0;sec<=windowSeconds;sec+=windowSeconds<=5?1:2)
                    g.DrawString(sec.ToString(),tick,text,area.Left-4*s+area.Width*sec/windowSeconds,area.Bottom+s);
                DrawWave(g,trace,ch,area,limit);
            }
            g.DrawString("双击导联查看详情   |   "+TimebaseLabel()+"   |   共用纵轴 ±"
                +(limit*ECG12Viewer.MillivoltsPerCode).ToString("0.00")+" mV（标称）",
                Font,text,10*s,ClientSize.Height-28*s);
        }
    }

    void DrawDetail(Graphics g) {
        float s=pixelScale;
        RectangleF area=DetailPlot();
        if(area.Width<140*s || area.Height<110*s) return;
        const double millivoltsPerCode=ECG12Viewer.MillivoltsPerCode;
        int lead=FocusedLead;
        double maxVoltage=fixedScale>0 ? fixedScale*millivoltsPerCode
            : 4*NiceStep(Math.Max(.02,leadPeak[lead]*millivoltsPerCode*1.07)/4);
        double scaleLimit=maxVoltage/millivoltsPerCode;
        using(var label=new Font(Font.FontFamily,19,FontStyle.Bold))
        using(var tick=new Font(Font.FontFamily,10))
        using(var info=new Font(Font.FontFamily,11))
        using(var text=new SolidBrush(Ink))
        using(var muted=new SolidBrush(Muted))
        using(var grid=new Pen(Color.FromArgb(232,235,238)))
        using(var major=new Pen(Color.FromArgb(197,205,212)))
        using(var axis=new Pen(Color.FromArgb(134,150,164),s))
        using(var trace=new Pen(TraceColor,1.35f*s))
        using(var centered=new StringFormat { Alignment=StringAlignment.Center })
        using(var right=new StringFormat { Alignment=StringAlignment.Far }) {
            g.FillRectangle(Brushes.White,10*s,7*s,ClientSize.Width-20*s,ClientSize.Height-14*s);
            g.DrawString(LeadName(lead)+(RawView?" 原始通道":" 导联"),label,text,25*s,18*s);
            g.DrawString(TimebaseLabel()+"   |   峰峰值 "+PeakLabel(lead),info,muted,25*s,51*s);
            g.DrawString("电压 (mV，标称)",tick,muted,area.Left,area.Top-23*s);
            int divisions=windowSeconds==1?5:windowSeconds==2?8:10;
            for(int i=0;i<=divisions*5;++i) {
                float x=area.Left+area.Width*i/(divisions*5);
                g.DrawLine(i%5==0?major:grid,x,area.Top,x,area.Bottom);
                if(i%5==0) {
                    var sec=(windowSeconds*i/(double)(divisions*5)).ToString("0.##",CultureInfo.InvariantCulture);
                    g.DrawString(sec,tick,text,new PointF(x,area.Bottom+8*s),centered);
                }
            }
            for(int i=0;i<=16;++i) {
                float y=area.Top+area.Height*i/16;
                g.DrawLine(i==8?axis:i%2==0?major:grid,area.Left,y,area.Right,y);
                if(i%2==0) {
                    var mv=(maxVoltage*(8-i)/8).ToString("0.###",CultureInfo.InvariantCulture);
                    g.DrawString(mv,tick,text,new PointF(area.Left-10*s,y-tick.GetHeight(g)/2),right);
                }
            }
            g.DrawRectangle(axis,area.X,area.Y,area.Width,area.Height);
            g.DrawString("时间 (s)",info,text,new PointF(area.Left+area.Width/2,area.Bottom+34*s),centered);
            g.DrawString("0 mV 为窗口基线",tick,muted,24*s,area.Bottom+49*s);
            DrawWave(g,trace,lead,area,scaleLimit);
            DrawReadout(g,info,text,area,lead,scaleLimit,right);
        }
    }

    string TimebaseLabel() {
        return plotted.Length==0?"等待数据":deviceTimed?
            "设备采样时间 · "+sampleRate+" SPS":"旧固件时基 · 250 SPS（假定）";
    }

    string PeakLabel(int lead) {
        return plotted.Length==0 || double.IsNaN(peakToPeak[lead])?"—":
            (peakToPeak[lead]*ECG12Viewer.MillivoltsPerCode).ToString("0.000")+" mV";
    }

    static double NiceStep(double step) {
        double power=Math.Pow(10,Math.Floor(Math.Log10(step)));
        double fraction=step/power;
        return power*(fraction<=1?1:fraction<=2?2:fraction<=2.5?2.5:fraction<=5?5:10);
    }

    internal int SampleAt(double time) {
        if(elapsed.Length==0 || time<elapsed[0] || time>elapsed[elapsed.Length-1]) return -1;
        int index=Array.BinarySearch(elapsed,time);
        if(index>=0) return index;
        index=~index;
        return time-elapsed[index-1]<=elapsed[index]-time?index-1:index;
    }

    void DrawReadout(Graphics g,Font font,Brush text,RectangleF area,int lead,double scaleLimit,StringFormat right) {
        if(!pointer.HasValue || !area.Contains(pointer.Value.X,pointer.Value.Y)) return;
        float s=pixelScale;
        int index=SampleAt(windowSeconds*(pointer.Value.X-area.Left)/(double)area.Width);
        if(index<0) return;
        double code=plotted[index][lead];
        float x=area.Left+area.Width*(float)(elapsed[index]/windowSeconds);
        string readout="t "+elapsed[index].ToString(sampleRate>1000?"0.0000":"0.000")+" s";
        using(var guide=new Pen(Color.FromArgb(84,114,147),s)) {
            guide.DashStyle=DashStyle.Dash;
            g.DrawLine(guide,x,area.Top,x,area.Bottom);
            if(double.IsNaN(code)) readout+="   ·   电压 —";
            else {
                double mv=(code-center[lead])*ECG12Viewer.MillivoltsPerCode;
                readout+="   ·   "+mv.ToString("+0.000;-0.000;0.000")+" mV";
                if(RawView) readout+="   ·   ADC "+code.ToString("N0");
                float y=TraceY(code,lead,area,scaleLimit);
                if(y>=area.Top && y<=area.Bottom) {
                    g.DrawLine(guide,area.Left,y,area.Right,y);
                    using(var dot=new SolidBrush(TraceColor))
                        g.FillEllipse(dot,x-3.3f*s,y-3.3f*s,6.6f*s,6.6f*s);
                }
            }
        }
        g.DrawString(readout,font,text,new PointF(area.Right,51*s),right);
    }

    void DrawWave(Graphics g,Pen trace,int ch,RectangleF area,double scaleLimit) {
        var clip=g.Save();
        g.SetClip(area);
        g.SmoothingMode=SmoothingMode.AntiAlias;
        g.PixelOffsetMode=PixelOffsetMode.HighQuality;
        DrawTrace(g,trace,ch,area,scaleLimit);
        g.Restore(clip);
    }

    void DrawTrace(Graphics g,Pen trace,int ch,RectangleF area,double scaleLimit) {
        if(plotted.Length<=3*area.Width) {
            var segment=new List<PointF>();
            for(int k=0;k<plotted.Length;++k) {
                double value=plotted[k][ch];
                if(double.IsNaN(value)) {
                    if(segment.Count>1) g.DrawLines(trace,segment.ToArray());
                    segment.Clear();
                    continue;
                }
                float x=area.Left+area.Width*(float)(elapsed[k]/windowSeconds);
                segment.Add(new PointF(x,TraceY(value,ch,area,scaleLimit)));
            }
            if(segment.Count>1) g.DrawLines(trace,segment.ToArray());
            return;
        }
        PointF? previous=null;
        for(int i=0;i<plotted.Length;) {
            double value=plotted[i][ch];
            if(double.IsNaN(value)) { previous=null; ++i; continue; }
            int column=(int)(area.Width*elapsed[i]/windowSeconds);
            double minimum=value, maximum=value;
            var first=new PointF(area.Left+column,TraceY(value,ch,area,scaleLimit));
            if(previous.HasValue) g.DrawLine(trace,previous.Value,first);
            do {
                value=plotted[i++][ch];
                minimum=Math.Min(minimum,value);
                maximum=Math.Max(maximum,value);
            } while(i<plotted.Length && !double.IsNaN(plotted[i][ch])
                && (int)(area.Width*elapsed[i]/windowSeconds)==column);
            g.DrawLine(trace,first.X,TraceY(minimum,ch,area,scaleLimit),
                first.X,TraceY(maximum,ch,area,scaleLimit));
            previous=new PointF(first.X,TraceY(value,ch,area,scaleLimit));
        }
    }
    float TraceY(double value,int lead,RectangleF area,double scaleLimit) {
        return area.Top+area.Height/2-(float)((value-center[lead])*area.Height/(2*scaleLimit));
    }
}
