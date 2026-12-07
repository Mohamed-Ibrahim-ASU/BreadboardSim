using System;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;

namespace SimGUI
{
    class Inductor : LeadedComponent
    {
        private static readonly Brush BodyFill = new SolidColorBrush(Color.FromRgb(0x7B, 0xC6, 0x7E));
        private static readonly Brush BodyOutline = new SolidColorBrush(Color.FromRgb(0x4D, 0x87, 0x51));
        private static readonly Brush[] BandColours =
        {
            Brushes.Silver, Brushes.DarkGoldenrod, Brushes.Black, Brushes.SaddleBrown, Brushes.Red,
            Brushes.DarkOrange, Brushes.Yellow, Brushes.Green, Brushes.Blue, Brushes.Violet,
            Brushes.Gray, Brushes.White
        };
        private static readonly double[] BandPositions = { 0.23, 0.39, 0.55, 0.77 };

        public Inductor(Circuit parent, Point origin) : base(parent, origin)
        {
            ComponentType = "Inductor";
            ID = parent.GetNextComponentName("L");
            ComponentValue = new Quantity("ind", "Inductance", "H") { Val = 1e-3, AllowZero = false };
            UpdateText();
        }

        public override void UpdateText()
        {
            UnmergedNetlist = "IND {r} {1} {2} ind=" +
                ComponentValue.Val.ToString("R", CultureInfo.InvariantCulture) + " rser=1";
            ToolTip = ComponentValue + " Inductor";
            if (Length != 0)
                Render();
        }

        public override void Render()
        {
            base.Render();

            double span = Is2D ? (EndPoint - ComponentPosition).Length / Constants.ScaleFactor : Math.Abs(Length);
            if (span == 0)
                return;

            double width = Math.Min(2.1, span * 0.85);
            double height = Math.Min(1.05, width * 0.55);
            double radius = height / 2;
            double left = (span - width) / 2;
            var transform = new TransformGroup();
            transform.Children.Add(new ScaleTransform(Constants.ScaleFactor, Constants.ScaleFactor));
            if (orientation == Orientation.Vertical)
                transform.Children.Add(new RotateTransform(90));

            var body = new RectangleGeometry(new Rect(left, -radius, width, height), radius, radius);
            Children.Add(new Path
            {
                Data = body,
                Fill = BodyFill,
                Stroke = BodyOutline,
                StrokeThickness = 0.035,
                RenderTransform = transform
            });

            double microhenries = ComponentValue.Val * 1e6;
            if (microhenries < 0.1 || microhenries >= 1e11 || double.IsNaN(microhenries))
                return;

            int multiplier = (int)Math.Floor(Math.Log10(microhenries)) - 1;
            int digits = (int)Math.Round(microhenries / Math.Pow(10, multiplier), MidpointRounding.AwayFromZero);
            if (digits == 100)
            {
                digits = 10;
                multiplier++;
            }
            if (multiplier < -2 || multiplier > 9)
                return;

            // A gold multiplier represents tenths of a microhenry, e.g. yellow-violet-gold for 4.7 µH.
            Brush[] bands = { BandColours[digits / 10 + 2], BandColours[digits % 10 + 2],
                              BandColours[multiplier + 2], Brushes.Silver };
            const double inset = 0.025;
            var bandClip = new RectangleGeometry(new Rect(left + inset, -radius + inset,
                width - 2 * inset, height - 2 * inset), radius - inset, radius - inset);
            double bandWidth = width * 0.11;
            for (int i = 0; i < bands.Length; i++)
            {
                double bandLeft = left + width * BandPositions[i] - bandWidth / 2;
                var stripe = new RectangleGeometry(new Rect(bandLeft, -radius, bandWidth, height));
                var band = new Path
                {
                    Data = new CombinedGeometry(GeometryCombineMode.Intersect, bandClip, stripe),
                    Fill = bands[i],
                    IsHitTestVisible = false,
                    RenderTransform = transform
                };
                SetZIndex(band, 1);
                Children.Add(band);
            }
        }
    }
}
