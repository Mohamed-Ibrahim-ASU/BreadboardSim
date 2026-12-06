using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace SimGUI
{
    class Photodiode : VariableComponent
    {
        // Equivalent reverse resistance at full illumination and in darkness.
        private const double LitResistance = 10000;
        private const double DarkResistance = 100000000;

        public Photodiode(Circuit parent, Point origin) : base(parent, origin)
        {
            ComponentType = "IR Photodiode";
            ID = parent.GetNextComponentName("PD");
            Background = Brushes.Transparent;
            LoadFootprintFromXml("ir_photodiode");
            Canvas.SetLeft(AdjustmentPanel, -PanelWidth / 2 + 0.5);
            Canvas.SetTop(AdjustmentPanel, 1.1);
            PostInit();
            UpdateSetpoint(0);
        }

        protected override void InteractiveClick(MouseButtonEventArgs e, bool isMouseDown)
        {
            if (e.ChangedButton == MouseButton.Left)
                base.InteractiveClick(e, isMouseDown);
        }

        protected override void UpdateSetpoint(double newValue)
        {
            // The base implementation sets the slider, which can raise ValueChanged again.
            if (newValue != AdjustmentSlider.Value)
            {
                AdjustmentSlider.Value = newValue;
                return;
            }

            base.UpdateSetpoint(newValue);
            double conductance = (1 - SetPoint) / LitResistance + SetPoint / DarkResistance;
            string parameter = "gphoto=" + conductance.ToString("G", CultureInfo.InvariantCulture);
            UnmergedNetlist = "DIODE {r} {1} {2} is=1e-12 n=1.5 " + parameter;
            ToolTip = "IR beam " + SetPoint.ToString("P0") + " blocked\nAnode at round edge, cathode at flat edge";
            AdjustmentPanel.ToolTip = ToolTip;
            ParentCircuit.ParentWindow.CurrentSimulator.SendChangeMessage("CHANGE " + ID + " " + parameter);
        }
    }
}
