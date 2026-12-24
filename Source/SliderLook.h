#pragma once

// The Windows 11 slider, without the start of its style tag. The names in braces stand for colors.
constexpr wchar_t SliderLook[] = LR"(TargetType="Slider">
 <Setter Property="UseSystemFocusVisuals" Value="True"/>
 <Setter Property="ManipulationMode" Value="None"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="Slider">
  <Grid x:Name="SliderContainer" Background="Transparent" Height="32">
   <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">
    <VisualState x:Name="Normal"/>
    <VisualState x:Name="PointerOver"><VisualState.Setters><Setter Target="HorizontalThumb.Opacity" Value="0.92"/></VisualState.Setters></VisualState>
    <VisualState x:Name="Pressed"><VisualState.Setters><Setter Target="HorizontalThumb.Opacity" Value="0.8"/></VisualState.Setters></VisualState>
    <VisualState x:Name="Disabled"><VisualState.Setters><Setter Target="SliderContainer.Opacity" Value="0.4"/></VisualState.Setters></VisualState>
   </VisualStateGroup></VisualStateManager.VisualStateGroups>
   <Grid x:Name="HorizontalTemplate">
    <Grid.ColumnDefinitions><ColumnDefinition Width="Auto"/><ColumnDefinition Width="Auto"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
    <Rectangle x:Name="HorizontalTrackRect" Grid.ColumnSpan="3" Height="4" RadiusX="2" RadiusY="2" Fill="{SwitchBorder}" VerticalAlignment="Center"/>
    <Rectangle x:Name="HorizontalDecreaseRect" Height="4" RadiusX="2" RadiusY="2" Fill="{Accent}" VerticalAlignment="Center"/>
    <Thumb x:Name="HorizontalThumb" Grid.Column="1" Width="20" Height="20" VerticalAlignment="Center" AutomationProperties.AccessibilityView="Raw"><Thumb.Template><ControlTemplate TargetType="Thumb">
     <Grid><Ellipse Fill="{Knob}" Stroke="{ControlBorder}" StrokeThickness="1"/><Ellipse Width="12" Height="12" Fill="{Accent}"/></Grid>
    </ControlTemplate></Thumb.Template></Thumb>
   </Grid>
  </Grid></ControlTemplate></Setter.Value></Setter>
</Style>)";
