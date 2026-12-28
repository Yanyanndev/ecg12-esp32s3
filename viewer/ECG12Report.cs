using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Globalization;

internal static class EcgSheet {
    static readonly string[] Names={"I","aVR","V1","V4","II","aVL","V2","V5","III","aVF","V3","V6"};
    static readonly int[] LimbLeads={0,4,8,1,5,9};
    static readonly int[] ChestLeads={2,6,10,3,7,11};
    const int RhythmLead=4;
    const int ReportDpi=300;
    const float PixelsPerMm=ReportDpi/25.4f;
    const float Speed=25;
    const float Left=23;
    const float SegmentWidth=5*Speed;
    const float Right=Left+SegmentWidth+6;
    const float FirstBaseline=58;
    const float RowSpacing=20;
    const float RhythmBaseline=181;
    const int GridTop=48;
    const int GridBottom=167;
    const int RhythmTop=171;
    const int RhythmBottom=191;

    internal static void Save(string path,double[][] rows,DateTime end,int sampleRate=250,double[] times=null) {
        int split=5*sampleRate;
        int measurementRate=sampleRate;
        if(times==null) {
            if(rows.Length!=10*sampleRate) throw new ArgumentException("需要 10 秒原始数据");
        } else {
            if(rows.Length!=times.Length || times.Length<2 || times[0]<0 || times[times.Length-1]>=10)
                throw new ArgumentException("时间戳超出报告窗口");
            split=Array.FindIndex(times,time=>time>=5);
            if(split<=0) throw new ArgumentException("采样时间不足 10 秒");
            measurementRate=(int)Math.Round((times.Length-1)/(times[times.Length-1]-times[0]));
        }
        double[] baseline=new double[12];
        for(int lead=0;lead<12;++lead) {
            var channel=new double[rows.Length];
            for(int i=0;i<rows.Length;++i) {
                channel[i]=rows[i][lead]*ECG12Viewer.MillivoltsPerCode;
                if(double.IsNaN(channel[i]) || double.IsInfinity(channel[i])) throw new ArgumentException("含无效导联");
            }
            Array.Sort(channel);
            baseline[lead]=(channel[(channel.Length-1)/2]+channel[channel.Length/2])/2;
        }
        float gain=ChooseGain(rows,baseline,split);
        var measures=EcgMeasurements.Analyze(rows,measurementRate);
        using(var image=new Bitmap((int)Math.Round(297*PixelsPerMm),(int)Math.Round(210*PixelsPerMm),PixelFormat.Format24bppRgb)) {
            image.SetResolution(ReportDpi,ReportDpi);
            using(var g=Graphics.FromImage(image))
            using(var grid=new Pen(Color.FromArgb(242,211,217),.10f))
            using(var major=new Pen(Color.FromArgb(215,145,156),.16f))
            using(var rule=new Pen(Color.FromArgb(186,186,186),.18f))
            using(var wave=new Pen(Color.FromArgb(28,28,28),.25f))
            using(var dark=new SolidBrush(Color.FromArgb(28,28,28)))
            using(var title=new Font("Microsoft YaHei UI",5.4f,FontStyle.Bold,GraphicsUnit.Pixel))
            using(var label=new Font("Microsoft YaHei UI",3.25f,FontStyle.Bold,GraphicsUnit.Pixel))
            using(var meta=new Font("Microsoft YaHei UI",2.85f,FontStyle.Regular,GraphicsUnit.Pixel))
            using(var centered=new StringFormat { Alignment=StringAlignment.Center }) {
                g.Clear(Color.White);
                g.ScaleTransform(PixelsPerMm,PixelsPerMm);
                g.SmoothingMode=SmoothingMode.AntiAlias;
                g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
                g.DrawString("十二导联心电图报告",title,dark,148.5f,6,centered);
                g.DrawLine(rule,8,15,289,15);
                g.DrawString("记录编号 __________________",meta,dark,8,18);
                g.DrawString("姓名 / 样本 ________________",meta,dark,8,23);
                g.DrawString("年龄 ______     性别 ______",meta,dark,8,28);
                g.DrawString("科室 ______     床号 ______",meta,dark,8,33);
                g.DrawString("导出时间 "+end.ToString("yyyy-MM-dd HH:mm:ss"),meta,dark,8,38);
                g.DrawString("心率 "+Value(measures.HeartRate)+" bpm     P 时限 "+Value(measures.PDuration)
                    +" ms     PR "+Value(measures.PrInterval)+" ms",meta,dark,87,18);
                g.DrawString("QRS "+Value(measures.QrsDuration)+" ms     QT / QTcB "+Value(measures.Qt)
                    +" / "+Value(measures.QtcBazett)+" ms",meta,dark,87,23);
                g.DrawString("P / QRS / T 轴 "+Value(measures.PAxis)+" / "+Value(measures.QrsAxis)
                    +" / "+Value(measures.TAxis)+" °",meta,dark,87,28);
                g.DrawString("RV5 / SV1 "+Value(measures.RV5,"0.00")+" / "+Value(measures.SV1,"0.00")
                    +" mV     RV5+SV1 "+Value(measures.VoltageSum,"0.00")+" mV",meta,dark,87,33);
                g.DrawString("医生复核 / 意见",label,dark,188,17.5f);
                g.DrawLine(rule,188,28,289,28);
                g.DrawLine(rule,188,34,289,34);
                g.DrawString("签名 __________________    日期 ______________",meta,dark,188,38);
                g.DrawLine(rule,8,44,289,44);

                DrawGrid(g,grid,major,Left,GridTop,(int)SegmentWidth,GridBottom-GridTop);
                DrawGrid(g,grid,major,Right,GridTop,(int)SegmentWidth,GridBottom-GridTop);
                for(int row=0;row<LimbLeads.Length;++row) {
                    float y=FirstBaseline+row*RowSpacing;
                    int limb=LimbLeads[row], chest=ChestLeads[row];
                    g.DrawString(Names[limb],label,dark,7,y-3);
                    g.DrawString(Names[chest],label,dark,Left+SegmentWidth+3,y-3,centered);
                    DrawCalibration(g,wave,y,gain);
                    Plot(g,wave,rows,limb,0,split,Left,y,gain,baseline[limb],sampleRate,times,0);
                    Plot(g,wave,rows,chest,split,rows.Length-split,Right,y,gain,baseline[chest],sampleRate,times,5);
                }
                g.DrawString("0 s",meta,dark,Left,167);
                g.DrawString("5 s",meta,dark,Right,167);
                g.DrawString("10 s",meta,dark,Right+SegmentWidth-6,167);

                DrawGrid(g,grid,major,Left,RhythmTop,(int)(2*SegmentWidth),RhythmBottom-RhythmTop);
                g.DrawString("II",label,dark,8,RhythmBaseline-5);
                g.DrawString("10 s",meta,dark,7,RhythmBaseline+1);
                DrawCalibration(g,wave,RhythmBaseline,gain);
                Plot(g,wave,rows,RhythmLead,0,rows.Length,Left,RhythmBaseline,gain,baseline[RhythmLead],sampleRate,times,0);

                g.DrawString("25 mm/s    "+Value(gain,"0.#")+" mm/mV（标称）    1 mV 标尺    "+sampleRate+" SPS（标称）",label,dark,8,195);
            }
            image.Save(path,ImageFormat.Png);
        }
    }

    static string Value(double? value,string format="0") {
        return value.HasValue?value.Value.ToString(format,CultureInfo.InvariantCulture):"—";
    }

    static float ChooseGain(double[][] rows,double[] baseline,int split) {
        var limbs=new Extent[LimbLeads.Length];
        var chest=new Extent[ChestLeads.Length];
        for(int row=0;row<LimbLeads.Length;++row) {
            limbs[row]=FindExtent(rows,LimbLeads[row],0,split,baseline);
            chest[row]=FindExtent(rows,ChestLeads[row],split,rows.Length-split,baseline);
        }
        var rhythm=FindExtent(rows,RhythmLead,0,rows.Length,baseline);
        foreach(float gain in new[]{10f,5f,2.5f})
            if(FitsColumn(limbs,gain) && FitsColumn(chest,gain)
                && RhythmBaseline-rhythm.Max*gain>=RhythmTop+1
                && RhythmBaseline-rhythm.Min*gain<=RhythmBottom-1) return gain;
        throw new ArgumentException("幅值超出导图可显示范围，请排除偏置或伪迹");
    }

    struct Extent {
        internal double Min;
        internal double Max;
    }

    static Extent FindExtent(double[][] rows,int lead,int start,int count,double[] baseline) {
        var extent=new Extent();
        for(int i=start;i<start+count;++i) {
            double mv=rows[i][lead]*ECG12Viewer.MillivoltsPerCode-baseline[lead];
            extent.Max=Math.Max(extent.Max,mv);
            extent.Min=Math.Min(extent.Min,mv);
        }
        return extent;
    }

    static bool FitsColumn(Extent[] leads,float gain) {
        double previousBottom=GridTop;
        for(int row=0;row<leads.Length;++row) {
            float y=FirstBaseline+row*RowSpacing;
            if(y-leads[row].Max*gain<previousBottom+1) return false;
            previousBottom=y-leads[row].Min*gain;
        }
        return previousBottom<=GridBottom-1;
    }

    static void DrawGrid(Graphics g,Pen grid,Pen major,float x,float y,int width,int height) {
        for(int i=0;i<=width;++i)
            g.DrawLine(i%5==0?major:grid,x+i,y,x+i,y+height);
        for(int i=0;i<=height;++i)
            g.DrawLine(i%5==0?major:grid,x,y+i,x+width,y+i);
    }

    static void DrawCalibration(Graphics g,Pen pen,float y,float gain) {
        g.DrawLines(pen,new[]{new PointF(15,y),new PointF(16,y),new PointF(16,y-gain),
            new PointF(21,y-gain),new PointF(21,y),new PointF(22,y)});
    }

    static void Plot(Graphics g,Pen pen,double[][] rows,int lead,int start,int count,float x,float y,float gain,double baseline,
                     int sampleRate,double[] times,int segmentStart) {
        var points=new PointF[count];
        for(int i=0;i<count;++i) {
            float mv=(float)(rows[start+i][lead]*ECG12Viewer.MillivoltsPerCode-baseline);
            double seconds=times==null?i/(double)sampleRate:times[start+i]-segmentStart;
            points[i]=new PointF(x+(float)(seconds*Speed),y-mv*gain);
        }
        g.DrawLines(pen,points);
    }
}
