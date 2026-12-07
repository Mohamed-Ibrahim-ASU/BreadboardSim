using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;

namespace SimGUI
{
    class Solenoid : Component
    {
        private const double PullInCurrent = 0.025;
        private const double DropOutCurrent = 0.012;
        private const double PlungerTravel = 0.60;
        private const double LabelInset = 0.10;
        private readonly TextBlock status;
        private readonly TranslateTransform plungerOffset = new TranslateTransform();
        private readonly Brush openLabelBrush = new SolidColorBrush(Color.FromRgb(0x86, 0xEF, 0xAC));
        private bool energized;

        public Solenoid(Circuit parent, Point origin) : base(parent, origin)
        {
            ComponentType = "5V Solenoid";
            ID = parent.GetNextComponentName("SOL");
            Background = Brushes.Transparent;
            LoadFootprintFromXml("solenoid_5v");
            UnmergedNetlist = "IND {r} {1} {2} ind=0.05 rser=100\r\nRES {r}.Rdamp {1} {2} res=1000";
            status = Children.OfType<TextBlock>().Single(text => text.Name == "coilState");
            var paths = Children.OfType<Path>();
            paths.Single(path => path.Name == "plunger").RenderTransform = plungerOffset;
            paths.Single(path => path.Name == "plungerBand").RenderTransform = plungerOffset;

            Rect bodyBounds = paths.Single(path => path.Name == "coilBody").Data.Bounds;
            status.Width = bodyBounds.Width - 2 * LabelInset;
            status.FontWeight = FontWeights.SemiBold;
            status.TextAlignment = TextAlignment.Center;
            status.IsHitTestVisible = false;
            status.Measure(new Size(status.Width, double.PositiveInfinity));
            Canvas.SetLeft(status, bodyBounds.Left + LabelInset);
            Canvas.SetTop(status, bodyBounds.Top + (bodyBounds.Height - status.DesiredSize.Height) / 2);
            UpdateCoilState(0);
        }

        private void UpdateCoilState(double current)
        {
            energized = current >= (energized ? DropOutCurrent : PullInCurrent);
            status.Text = energized ? "OPEN" : "CLOSED";
            status.Foreground = energized ? openLabelBrush : Brushes.Gainsboro;
            plungerOffset.Y = energized ? PlungerTravel : 0;
            ToolTip = status.Text + "\nCoil current " + (current * 1000).ToString("F1") + " mA";
        }

        public override void UpdateFromSimulation(int numberOfUpdates, Simulator sim, SimulationEvent eventType)
        {
            base.UpdateFromSimulation(numberOfUpdates, sim, eventType);
            if (eventType == SimulationEvent.TICK)
            {
                int variable = sim.GetComponentPinCurrentVarId(ID, 1);
                double current = variable == -1 ? 0 : Math.Abs(sim.GetValueOfVar(variable, 0));
                UpdateCoilState(double.IsNaN(current) || double.IsInfinity(current) ? 0 : current);
            }
            else if (eventType == SimulationEvent.STOPPED)
            {
                UpdateCoilState(0);
            }
        }
    }
}
