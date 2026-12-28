using System;
using System.Collections.Generic;

internal sealed class EcgMeasurements {
    internal double? HeartRate, PDuration, PrInterval, QrsDuration, Qt, QtcBazett;
    internal double? PAxis, QrsAxis, TAxis, RV5, SV1;
    internal double? VoltageSum {
        get { return RV5 + SV1; }
    }

    // Only independent channels vote on wave boundaries. Derived limb leads
    // contain no additional timing information.
    static readonly int[] IndependentLeads={0,4,2,6,10,3,7,11};
    const int V1Column=2;
    const int V5Column=6;

    struct Wave {
        internal int Start, Peak, End;
        internal Wave(int start, int peak, int end) {
            Start=start;
            Peak=peak;
            End=end;
        }
    }

    internal static EcgMeasurements Analyze(double[][] rows, int sampleRate) {
        return new Analyzer(sampleRate).Measure(rows);
    }

    sealed class Analyzer {
        readonly int samplesPerSecond;

        internal Analyzer(int sampleRate) {
            samplesPerSecond=sampleRate;
        }

        int Samples(double milliseconds) {
            return (int)Math.Round(milliseconds*samplesPerSecond/1000.0);
        }

        internal EcgMeasurements Measure(double[][] rows) {
            var result=new EcgMeasurements();
            if(rows.Length<2*samplesPerSecond) return result;
            var signal=new double[IndependentLeads.Length][];
            for(int lead=0;lead<signal.Length;++lead) {
                int channel=IndependentLeads[lead];
                signal[lead]=new double[rows.Length];
                for(int i=0;i<rows.Length;++i) {
                    double mv=rows[i][channel]*ECG12Viewer.MillivoltsPerCode;
                    if(double.IsNaN(mv) || double.IsInfinity(mv)) return result;
                    signal[lead][i]=mv;
                }
            }

            var slopes=SpatialSlope(signal,false);
            var energy=Average(slopes,Samples(28));
            double background=Percentile(energy,.50);
            double threshold=Math.Max(.012,Math.Max(
                background+5*MedianDeviation(energy,background),.24*Percentile(energy,.98)));
            var beats=FindBeats(slopes,energy,threshold);
            if(beats.Count<3) return result;
            var intervals=new List<double>();
            for(int i=1;i<beats.Count;++i) intervals.Add(beats[i].Peak-beats[i-1].Peak);
            double rr=Percentile(intervals.ToArray(),.50);
            if(rr>Samples(2850)) return result;
            result.HeartRate=60.0*samplesPerSecond/rr;
            bool regular=intervals.FindAll(interval=>Math.Abs(interval-rr)<=.17*rr).Count>=.80*intervals.Count;

            int pre=Math.Min(Samples(410),(int)(rr*.54));
            int post=Math.Min(Samples(700),(int)(rr*.76));
            var aligned=new List<int>();
            for(int i=1;i<beats.Count-1;++i) {
                int center=beats[i].Peak;
                if(center>=pre && center+post<rows.Length
                    && Math.Abs(intervals[i-1]-rr)<=.25*rr
                    && Math.Abs(intervals[i]-rr)<=.25*rr) aligned.Add(center);
            }
            if(aligned.Count<3) return result;

            var template=RepresentativeBeat(signal,aligned,pre,post);
            var templateSlope=SpatialSlope(template,true);
            Wave qrs;
            if(!FindQrs(templateSlope,pre,true,out qrs)) return result;
            result.QrsDuration=Duration(qrs.Start,qrs.End);

            var baselines=new double[template.Length];
            var noise=new double[template.Length];
            int prEnd=qrs.Start-Samples(12);
            int prStart=Math.Max(0,prEnd-Samples(24));
            for(int lead=0;lead<template.Length;++lead) {
                baselines[lead]=MedianBetween(template[lead],prStart,prEnd);
                noise[lead]=NoiseFloor(template[lead],prStart,prEnd);
            }
            result.QrsAxis=Axis(template,baselines,qrs,.015);
            result.RV5=Deflection(template[V5Column],baselines[V5Column],qrs,true,noise[V5Column]);
            result.SV1=Deflection(template[V1Column],baselines[V1Column],qrs,false,noise[V1Column]);

            Wave p;
            if(regular && FindWave(template,noise,Math.Max(1,qrs.Start-Samples(285)),
                qrs.Start-Samples(12),true,out p) && HasRepeatableP(signal,template,aligned,pre,p)) {
                result.PDuration=Duration(p.Start,p.End);
                result.PrInterval=Duration(p.Start,qrs.Start);
                result.PAxis=Axis(template,baselines,p,.006);
            }
            Wave t;
            int tLimit=Math.Min(pre+(int)(.65*rr),template[0].Length-1);
            if(FindWave(template,noise,qrs.End+Samples(30),tLimit,false,out t)) {
                result.Qt=Duration(qrs.Start,t.End);
                if(regular) result.QtcBazett=result.Qt/Math.Sqrt(rr/samplesPerSecond);
                result.TAxis=Axis(template,baselines,t,.010);
            }
            return result;
        }

        double Duration(int start, int end) {
            return (end-start)*1000.0/samplesPerSecond;
        }

        double[] SpatialSlope(double[][] signal,bool includeLocalizedDeflections) {
            int count=signal[0].Length;
            int radius=Samples(8);
            var changes=new double[signal.Length];
            var slope=new double[count];
            for(int i=radius;i<count-radius;++i) {
                for(int lead=0;lead<signal.Length;++lead)
                    changes[lead]=Math.Abs(signal[lead][i+radius]-signal[lead][i-radius]);
                Array.Sort(changes);
                slope[i]=includeLocalizedDeflections?(changes[4]+changes[5]+changes[6]+changes[7])/4
                    :(changes[3]+changes[4])/2;
            }
            return Average(slope,Samples(4));
        }

        List<Wave> FindBeats(double[] slopes, double[] energy, double threshold) {
            var candidates=new List<int>();
            int separation=Samples(260);
            int edge=Samples(136);
            for(int i=edge;i<energy.Length-edge;++i) {
                if(energy[i]<threshold || energy[i]<energy[i-1] || energy[i]<=energy[i+1]) continue;
                int last=candidates.Count-1;
                if(last<0 || i-candidates[last]>=separation) candidates.Add(i);
                else if(energy[i]>energy[candidates[last]]) candidates[last]=i;
            }

            var beats=new List<Wave>();
            foreach(int anchor in candidates) {
                Wave qrs;
                if(FindQrs(slopes,anchor,false,out qrs)) beats.Add(new Wave(qrs.Start,anchor,qrs.End));
            }
            return beats;
        }

        bool FindQrs(double[] slopes, int anchor, bool measureBounds, out Wave wave) {
            wave=default(Wave);
            int from=anchor-Samples(120), to=anchor+Samples(140);
            if(from<1 || to>=slopes.Length-1) return false;
            int peak=anchor;
            for(int i=anchor-Samples(36);i<=anchor+Samples(36);++i)
                if(slopes[i]>slopes[peak]) peak=i;

            double threshold=measureBounds?Math.Max(.0025,.035*slopes[peak]):Math.Max(.005,.095*slopes[peak]);
            int quiet=Samples(measureBounds?20:16);
            int start=QuietEdge(slopes,peak,from,threshold,quiet);
            int end=QuietEdge(slopes,peak,to,threshold,quiet);
            if(start<0 || end<0) return false;
            double width=Duration(start,end);
            if(width<(measureBounds?40:48) || width>(measureBounds?205:213) || anchor<start || anchor>end) return false;
            wave=new Wave(start,peak,end);
            return true;
        }

        double[][] RepresentativeBeat(double[][] signal, List<int> anchors, int pre, int post) {
            var result=new double[signal.Length][];
            var points=new double[anchors.Count];
            var offsets=new double[anchors.Count];
            for(int lead=0;lead<signal.Length;++lead) {
                for(int beat=0;beat<anchors.Count;++beat)
                    offsets[beat]=MedianBetween(signal[lead],anchors[beat]-Samples(96),anchors[beat]-Samples(76));
                var aligned=new double[pre+post+1];
                for(int i=0;i<aligned.Length;++i) {
                    for(int beat=0;beat<anchors.Count;++beat)
                        points[beat]=signal[lead][anchors[beat]-pre+i]-offsets[beat];
                    Array.Sort(points);
                    aligned[i]=(points[(points.Length-1)/2]+points[points.Length/2])/2;
                }
                result[lead]=aligned;
            }
            return result;
        }

        bool HasRepeatableP(double[][] signal,double[][] template,List<int> anchors,int pre,Wave p) {
            int[] votes=new int[anchors.Count];
            int width=p.End-p.Start;
            for(int lead=0;lead<template.Length;++lead) {
                var shape=new double[width-1];
                double templatePower=0;
                for(int j=1;j<width;++j) {
                    shape[j-1]=RelativeToChord(template[lead],p.Start,width,j);
                    templatePower+=shape[j-1]*shape[j-1];
                }
                if(Math.Sqrt(templatePower/shape.Length)<.010) continue;

                for(int beat=0;beat<anchors.Count;++beat) {
                    int start=anchors[beat]-pre+p.Start;
                    double power=0, projection=0;
                    for(int j=1;j<width;++j) {
                        double sample=RelativeToChord(signal[lead],start,width,j);
                        power+=sample*sample;
                        projection+=sample*shape[j-1];
                    }
                    double scale=projection/templatePower;
                    if(scale>=.5 && scale<=1.8 && projection>=.78*Math.Sqrt(power*templatePower)) ++votes[beat];
                }
            }
            return Array.FindAll(votes,count=>count>=2).Length>=Math.Ceiling(.75*anchors.Count);
        }

        static double RelativeToChord(double[] signal,int start,int width,int offset) {
            double position=offset/(double)width;
            return signal[start+offset]-((1-position)*signal[start]+position*signal[start+width]);
        }

        bool FindWave(double[][] template, double[] noise, int from, int to,
                      bool atrial, out Wave wave) {
            wave=default(Wave);
            if(to-from<Samples(50)) return false;
            var candidates=new List<Wave>();
            for(int lead=0;lead<template.Length;++lead) {
                var smoothed=Average(template[lead],Samples(atrial?12:16));
                Wave lobe;
                if(FindLobe(smoothed,noise[lead],from,to,atrial,out lobe)) candidates.Add(lobe);
            }

            int tolerance=Samples(atrial?42:70);
            var group=new List<Wave>();
            foreach(var candidate in candidates) {
                var cluster=candidates.FindAll(other=>Math.Abs(other.Peak-candidate.Peak)<=tolerance);
                if(cluster.Count>group.Count) group=cluster;
            }
            if(group.Count<2) return false;

            if(atrial) {
                int middleStart=(int)Percentile(group.ConvertAll(candidate=>(double)candidate.Start).ToArray(),.50);
                int middleEnd=(int)Percentile(group.ConvertAll(candidate=>(double)candidate.End).ToArray(),.50);
                group.RemoveAll(candidate=>Math.Abs(candidate.Start-middleStart)>tolerance
                    || Math.Abs(candidate.End-middleEnd)>tolerance);
            } else {
                // A late T offset is useful when another independent lead
                // supports it. Discard isolated offsets from a second lobe.
                group.Sort((a,b)=>a.End.CompareTo(b.End));
                while(group.Count>=2 && group[group.Count-1].End-group[group.Count-2].End>Samples(40))
                    group.RemoveAt(group.Count-1);
            }
            if(group.Count<2) return false;
            int startIndex=(int)Math.Round(Percentile(group.ConvertAll(candidate=>(double)candidate.Start).ToArray(),.20));
            int peakIndex=(int)Math.Round(Percentile(group.ConvertAll(candidate=>(double)candidate.Peak).ToArray(),.50));
            int endIndex=(int)Math.Round(Percentile(group.ConvertAll(candidate=>(double)candidate.End).ToArray(),.80));
            wave=new Wave(startIndex,peakIndex,endIndex);
            return true;
        }

        bool FindLobe(double[] signal,double noise,int from,int to,bool atrial,out Wave wave) {
            wave=default(Wave);
            int radius=Samples(atrial?88:160);
            int margin=Samples(atrial?20:32);
            double best=Math.Max(atrial?.017:.035,6*noise);
            foreach(int polarity in new[]{1,-1}) {
                var values=Array.ConvertAll(signal,value=>polarity*value);
                for(int peak=from+margin;peak<=to-margin;++peak) {
                    if(values[peak]<values[peak-1] || values[peak]<=values[peak+1]) continue;
                    int left=Minimum(values,Math.Max(from,peak-radius),peak-1);
                    int right=Minimum(values,peak+1,Math.Min(to,peak+radius));
                    double rising=values[peak]-values[left], falling=values[peak]-values[right];
                    double prominence=Math.Min(rising,falling);
                    if(prominence<=best) continue;

                    double floor=Math.Max(.003,2*noise);
                    double leftThreshold=values[left]+Math.Max(floor,.09*rising);
                    double rightThreshold=values[right]+Math.Max(floor,.09*falling);
                    int start=QuietEdge(values,peak,left,leftThreshold,1);
                    int end=QuietEdge(values,peak,right,rightThreshold,1);
                    if(start<0 || end<0 || end>=to-Samples(8)) continue;
                    double duration=Duration(start,end);
                    if(duration<(atrial?38:66) || duration>(atrial?165:325)) continue;
                    best=prominence;
                    wave=new Wave(start,peak,end);
                }
            }
            return wave.End>0;
        }

        static int Minimum(double[] values,int start,int end) {
            int index=start;
            for(int i=start+1;i<=end;++i)
                if(values[i]<values[index]) index=i;
            return index;
        }

        static double? Axis(double[][] template, double[] baselines, Wave wave, double floor) {
            double sumI=0,sumII=0;
            for(int i=wave.Start;i<=wave.End;++i) {
                sumI+=template[0][i]-baselines[0];
                sumII+=template[1][i]-baselines[1];
            }
            double x=sumI;
            double y=(2*sumII-sumI)/Math.Sqrt(3);
            if(Math.Sqrt(x*x+y*y)/(wave.End-wave.Start+1)<floor) return null;
            return Math.Atan2(y,x)*180.0/Math.PI;
        }

        static double? Deflection(double[] signal, double baseline, Wave qrs, bool positive, double noise) {
            double floor=Math.Max(.01,4*noise);
            double peak=0;
            int begin=qrs.Start;
            if(!positive) {
                // S follows a positive R. A wholly negative QS uses its trough.
                for(int i=qrs.Start+1;i<qrs.End;++i) {
                    if(signal[i]-baseline>=floor && signal[i]>signal[i-1] && signal[i]>=signal[i+1]) {
                        begin=i+1;
                        break;
                    }
                }
            }
            for(int i=begin;i<=qrs.End;++i)
                peak=Math.Max(peak,positive?signal[i]-baseline:baseline-signal[i]);
            return peak>=floor?(double?)peak:null;
        }

        static int QuietEdge(double[] values, int peak, int limit, double threshold, int quietSamples) {
            int step=Math.Sign(limit-peak);
            if(step==0) return -1;
            int quiet=0;
            for(int i=peak+step;i!=limit+step;i+=step) {
                quiet=values[i]<=threshold?quiet+1:0;
                if(quiet>=quietSamples) return i-step*(quiet-1);
            }
            return -1;
        }

        static double NoiseFloor(double[] signal,int from,int to) {
            var residual=new double[to-from+1];
            for(int i=from;i<=to;++i)
                residual[i-from]=Math.Abs(signal[i]-(signal[Math.Max(0,i-1)]+signal[i+1])/2);
            return Percentile(residual,.50);
        }

        static double MedianBetween(double[] values,int from,int to) {
            var section=new double[to-from+1];
            Array.Copy(values,from,section,0,section.Length);
            return Percentile(section,.50);
        }

        static double MedianDeviation(double[] values,double center) {
            return Percentile(Array.ConvertAll(values,value=>Math.Abs(value-center)),.50);
        }

        static double Percentile(double[] values,double percentile) {
            values=(double[])values.Clone();
            Array.Sort(values);
            double position=(values.Length-1)*percentile;
            int lower=(int)position;
            double fraction=position-lower;
            return values[lower]+fraction*(values[(int)Math.Ceiling(position)]-values[lower]);
        }

        static double[] Average(double[] values,int radius) {
            var sums=new double[values.Length+1];
            for(int i=0;i<values.Length;++i) sums[i+1]=sums[i]+values[i];
            var result=new double[values.Length];
            for(int i=0;i<values.Length;++i) {
                int left=Math.Max(0,i-radius), right=Math.Min(values.Length,i+radius+1);
                result[i]=(sums[right]-sums[left])/(right-left);
            }
            return result;
        }
    }
}

