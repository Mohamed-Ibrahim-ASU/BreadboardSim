using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Shapes;

namespace SimGUI
{
    class DipSwitch : Component
    {
        private const int DefaultPositionCount = 4;
        private const int MaxPositionCount = 8;
        private int positionCount = DefaultPositionCount;
        private Rectangle[] sliders;
        private int closedContacts;

        public int PositionCount { get { return positionCount; } }

        public DipSwitch(Circuit parent, Point origin) : base(parent, origin)
        {
            ComponentType = "DIP Switch";
            ID = parent.GetNextComponentName("SW");
            Background = Brushes.Transparent;
            RebuildFootprint();
            UpdateContacts();
        }

        private void RebuildFootprint()
        {
            Children.Clear();
            PinPositions.Clear();
            PinNames.Clear();
            sliders = new Rectangle[positionCount];

            for (int position = 0; position < positionCount; ++position)
            {
                AddPin(position + 1, position, 3, position + 1);
                AddPin(2 * positionCount - position, position, 0, position + 1);
            }

            var body = AddRectangle(-0.44, 0.25, positionCount - 0.12, 2.5, new SolidColorBrush(Color.FromRgb(124, 36, 46)));
            body.Stroke = new SolidColorBrush(Color.FromRgb(79, 23, 32));
            body.StrokeThickness = 0.06;
            var slotFill = new SolidColorBrush(Color.FromRgb(57, 24, 29));
            for (int position = 0; position < positionCount; ++position)
            {
                AddRectangle(position - 0.34, 0.62, 0.68, 1.34, slotFill);
                sliders[position] = AddRectangle(position - 0.31, 1.42, 0.62, 0.48, Brushes.WhiteSmoke);

                var label = new TextBlock { Text = (position + 1).ToString(), FontSize = 0.56, Foreground = Brushes.White };
                Canvas.SetLeft(label, position - 0.16);
                Canvas.SetTop(label, 2.02);
                Children.Add(label);
            }
        }

        private Rectangle AddRectangle(double x, double y, double width, double height, Brush fill)
        {
            var rectangle = new Rectangle { Width = width, Height = height, Fill = fill };
            Canvas.SetLeft(rectangle, x);
            Canvas.SetTop(rectangle, y);
            Children.Add(rectangle);
            return rectangle;
        }

        private void AddPin(int pin, int x, int y, int contact)
        {
            PinPositions.Add(pin, new Point(x, y));
            PinNames.Add(pin, pin + ". Switch " + contact);
            double leadTop = y == 0 ? -0.16 : 2.65;
            Children.Add(new Path
            {
                Name = "pin" + pin,
                Data = new RectangleGeometry(new Rect(x - 0.14, leadTop, 0.28, 0.51)),
                Fill = Brushes.Silver,
                ToolTip = PinNames[pin]
            });
        }

        protected override void InteractiveClick(MouseButtonEventArgs e, bool isMouseDown)
        {
            if (!isMouseDown || e.ChangedButton != MouseButton.Left)
                return;

            var point = e.GetPosition(this);
            int position = (int)Math.Floor(point.X + 0.5);
            if (position < 0 || position >= positionCount || point.Y < 0.55 || point.Y > 2)
                return;

            closedContacts ^= 1 << position;
            UpdateContacts();
            ParentCircuit.ParentWindow.CurrentSimulator.SendChangeMessage(
                "CHANGE " + ID + "." + (position + 1) + " res=" + Resistance(position));
        }

        private bool IsClosed(int position)
        {
            return (closedContacts & (1 << position)) != 0;
        }

        private string Resistance(int position)
        {
            return Switch.ContactResistance(IsClosed(position)).ToString(CultureInfo.InvariantCulture);
        }

        internal bool HasValidPlacement()
        {
            var buses = GetConnectedBreadboardNets();
            for (int position = 0; position < positionCount; ++position)
            {
                string busA = buses[position + 1];
                string busB = buses[2 * positionCount - position];
                if (busA == busB || busA.StartsWith(Breadboard.InvalidNetPrefix, StringComparison.Ordinal)
                    || busB.StartsWith(Breadboard.InvalidNetPrefix, StringComparison.Ordinal))
                    return false;
            }
            return true;
        }

        private void UpdateContacts()
        {
            var contacts = new string[3 * positionCount];
            for (int position = 0; position < positionCount; ++position)
            {
                int pinA = position + 1;
                int pinB = 2 * positionCount - position;
                Canvas.SetTop(sliders[position], IsClosed(position) ? 0.68 : 1.42);
                sliders[position].ToolTip = "Switch " + pinA + (IsClosed(position) ? " on" : " off");
                contacts[3 * position] = "RES {r}." + pinA + " {" + pinA + "} {" + pinB + "} res=" + Resistance(position);
                // Reference both terminals to the 0 V rail so either can be the unloaded output.
                // A 100 kΩ bleed draws 50 µA at 5 V, above the solver's 1 µA current tolerance.
                contacts[3 * position + 1] = "RES {r}.bleed" + pinA + " {" + pinA + "} _power_GND res=1e5";
                contacts[3 * position + 2] = "RES {r}.bleed" + pinB + " {" + pinB + "} _power_GND res=1e5";
            }
            UnmergedNetlist = string.Join("\r\n", contacts);
        }

        protected override bool SetupPropertiesDialog(ComponentProperties dialog)
        {
            var choices = new ComboBox
            {
                ItemsSource = Enumerable.Range(1, MaxPositionCount),
                SelectedItem = positionCount,
                VerticalAlignment = VerticalAlignment.Center
            };
            dialog.CustomGrid.Children.Add(new Label { Content = "Switch positions", Target = choices });
            Grid.SetColumn(choices, 1);
            dialog.CustomGrid.Children.Add(choices);
            return true;
        }

        protected override void AfterPropertiesDialog(ComponentProperties dialog)
        {
            var choices = dialog.CustomGrid.Children.OfType<ComboBox>().Single();
            ApplySettings((int)choices.SelectedItem, closedContacts);
        }

        private void ApplySettings(int positions, int contacts)
        {
            bool resized = positionCount != positions;
            positionCount = positions;
            closedContacts = contacts & ((1 << positionCount) - 1);
            if (resized)
                RebuildFootprint();

            UpdateContacts();
            if (resized && ParentCircuit.Components.Contains(this))
                ParentCircuit.UpdateNetConnectivity();
        }

        public override Dictionary<string, string> SaveParameters()
        {
            var parameters = base.SaveParameters();
            parameters.Add("positions", positionCount.ToString(CultureInfo.InvariantCulture));
            parameters.Add("contacts", closedContacts.ToString(CultureInfo.InvariantCulture));
            return parameters;
        }

        public override void LoadParameters(Dictionary<string, string> parameters)
        {
            base.LoadParameters(parameters);
            string value;
            int positions;
            if (!parameters.TryGetValue("positions", out value) || !int.TryParse(value, out positions)
                || positions < 1 || positions > MaxPositionCount)
                positions = DefaultPositionCount;

            int savedContacts;
            if (!parameters.TryGetValue("contacts", out value) || !int.TryParse(value, out savedContacts))
                savedContacts = 0;
            ApplySettings(positions, savedContacts);
        }
    }
}
